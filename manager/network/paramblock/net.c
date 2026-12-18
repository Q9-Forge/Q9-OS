/* Single-core parameter-block binding. Only netd calls into the driver.
 * The service handler exchanges owned copies with netd under IRQ exclusion. */
#include "q9_port.h"
#include "q9k_sysglob.h"
#include "q9k_syscall.h"
#include "q9k_svcnum.h"
#include "q9k_task.h"
#include "q9net.h"
#include "net.h"
#include "../common/socket.h"
#include "../common/service.h"
#include "../common/recovery.h"
#include "q9k_string.h"

static struct q9_net_link net;
static q9_net_entry dispatch;
static void *instance;
static volatile uint32_t ticket,state,rtt;
#ifdef Q9_NETCHECK_SERIAL
static uint32_t bench;
static uint8_t digest[32];
static int pinned;
static uint8_t terminal_key[32];
static Q9X_ModDirEntry *terminal_server;

void q9_net_terminal_key(const uint8_t *key)
{
    Q9X_ModDirEntry *entry=NULL;
    if(!bench || Q9X_ModDirFind(&Q9X_g.moddir,"q9term",Q9X_MT_PROGRAM,&entry) ||
       entry->group) return;
    terminal_server=entry;
    memcpy(terminal_key,key,sizeof terminal_key);
}
uint32_t q9_net_bench(uint32_t peer,const uint8_t *pin)
{
    uint32_t addr=net.address;
    if(!net.lease || !net.prefix || !peer || addr==peer ||
       (peer^addr)>>(32-net.prefix)) return 0;
    bench=peer;
    pinned=pin!=NULL;
    if(pin) memcpy(digest,pin,sizeof digest);
    return addr;
}
#endif
static struct q9_net_job job;

/* Each endpoint has an independent mailbox. The caller can only fill an
 * idle mailbox or consume a completed one. Only netd touches protocol state. */
enum mailbox_state { FREE_SLOT, IDLE_SLOT, REQUEST_SLOT, REPLY_SLOT };
struct mailbox {
    enum mailbox_state phase;
    uint32_t incarnation,handle;
    struct q9_net_job request;
};
static struct mailbox slots[Q9_TCP_SLOTS];
static uint32_t serial;

static uint32_t stream_exchange(uint8_t *pb,Q9X_Process *caller,uint32_t id,uint32_t op)
{
    unsigned n=Q9X_PbGet16(pb,Q9_NET_LENGTH),port=Q9X_PbGet16(pb,Q9_NET_PORT);
    uint32_t addr=Q9X_PbGet32(pb,Q9_NET_ADDRESS);
    if(state==Q9_PING_OFFLINE) return Q9_ERR_NOTRDY;
    if(op>Q9_CONN_RELEASE || n>Q9_NET_CAP || (op!=Q9_CONN_SEND && n) ||
       (op==Q9_CONN_OPEN && (!addr || !port)) ||
       (op==Q9_CONN_RECV && (!port || port>Q9_NET_CAP))) return Q9_ERR_PARAM;
    for(unsigned i=0;i<Q9_TCP_SLOTS;i++) {
        struct mailbox *m=&slots[i];
        struct q9_net_job *r=&m->request;
        if(!id && op==Q9_CONN_OPEN) {
            if(m->phase!=FREE_SLOT) continue;
        } else {
            if(m->phase==FREE_SLOT || r->owner!=caller->id ||
               m->incarnation!=caller->incarnation) continue;
            if(id) {
                if(r->ticket!=id || r->op!=op || m->phase==IDLE_SLOT) continue;
                if(m->phase==REQUEST_SLOT) {
                    Q9X_PbPut32(pb,Q9_NET_STATE,Q9_PING_PENDING);
                    return 0;
                }
                Q9X_PbPut32(pb,Q9_NET_STATE,Q9_PING_DONE);
                Q9X_PbPut32(pb,Q9_NET_ADDRESS,r->address);
                Q9X_PbPut16(pb,Q9_NET_LENGTH,r->length);
                memcpy(pb+Q9_NET_DATA,r->bytes,r->length);
                m->phase=m->handle?IDLE_SLOT:FREE_SLOT;
                return 0;
            }
            if(!addr || m->handle!=addr) continue;
            if(m->phase!=IDLE_SLOT) return Q9_ERR_EAGAIN;
        }
        memset(r,0,sizeof *r);
        if(!++serial) ++serial;
        m->incarnation=caller->incarnation;
        r->ticket=serial;r->owner=caller->id;r->op=op;
        r->address=addr;r->port=port;r->length=n;
        memcpy(r->bytes,pb+Q9_NET_DATA,n);
        m->phase=REQUEST_SLOT;
        Q9X_PbPut32(pb,Q9_NET_TICKET,r->ticket);
        Q9X_PbPut32(pb,Q9_NET_STATE,Q9_PING_PENDING);
        return 0;
    }
    return !id && op==Q9_CONN_OPEN?Q9_ERR_FULL:Q9_ERR_PARAM;
}

static void service_streams(void)
{
    for(unsigned i=0;i<Q9_TCP_SLOTS;i++) {
        struct mailbox *m=&slots[i];
        struct q9_net_job *r=&m->request;
        uint32_t flags=Q9X_IrqSave();
        if(m->phase==FREE_SLOT) { Q9X_IrqRestore(flags);continue; }
        Q9X_Process *p=Q9X_ProcLookup(&Q9X_g.procs,r->owner);
        int expired=!p || p->incarnation!=m->incarnation ||
                    p->state==Q9X_PROC_DEAD || p->state==Q9X_PROC_ZOMBIE;
        if(expired && m->handle) {
            r->op=Q9_CONN_RELEASE;r->address=m->handle;
            m->phase=REQUEST_SLOT;
        } else if(expired) m->phase=FREE_SLOT;
        int pending=m->phase==REQUEST_SLOT;
        Q9X_IrqRestore(flags);
        if(!pending) continue;
        int rc=dispatch(instance,Q9_NET_STREAM_ABI,NULL,r);
        flags=Q9X_IrqSave();
        if(rc || r->length>Q9_NET_CAP) {
            r->address=-Q9_ERR_UNKSVC;r->length=0;
        }
        if(r->op==Q9_CONN_OPEN && (int32_t)r->address>0) m->handle=r->address;
        if(r->op==Q9_CONN_RELEASE) m->handle=0;
        m->phase=expired?FREE_SLOT:REPLY_SLOT;
        Q9X_IrqRestore(flags);
    }
}

static uint32_t exchange(uint8_t *pb,void *context)
{
    (void)context;
    Q9X_Process *caller=Q9X_g.sched.current;
    int query=Q9X_PbGet16(pb,Q9X_PB_CODE)==Q9_SVC_Q9_QUERY;
    unsigned need=query?Q9_QUERY_SIZE:Q9_NET_SIZE;
    if(!Q9X_ProcessOwns(caller,(uintptr_t)pb,need) ||
       Q9X_PbGet32(pb,Q9X_PB_PARAMSIZE)<need) return Q9_ERR_PARAM;
    uint32_t id=Q9X_PbGet32(pb,Q9_NET_TICKET);
#ifdef Q9_NETCHECK_SERIAL
    if(query && !id && Q9X_PbGet32(pb,Q9_NET_OP)==Q9_TERM_CLAIM) {
        if(!terminal_server || caller->module_entry!=terminal_server ||
           state==Q9_PING_OFFLINE) return Q9_ERR_PERMIT;
        terminal_server=NULL;
        memcpy(pb+Q9_NET_DATA,terminal_key,sizeof terminal_key);
        memset(terminal_key,0,sizeof terminal_key);
        Q9X_PbPut32(pb,Q9_NET_STATE,Q9_PING_DONE);
        Q9X_PbPut16(pb,Q9_NET_LENGTH,32);
        return 0;
    }
#endif
    if(query && Q9X_PbGet32(pb,Q9_NET_OP)>=Q9_CONN_OPEN &&
       Q9X_PbGet32(pb,Q9_NET_OP)<=Q9_CONN_RELEASE)
        return stream_exchange(pb,caller,id,Q9X_PbGet32(pb,Q9_NET_OP));
#ifdef Q9_NETCHECK_SERIAL
    /* Out-of-band trust anchor. Never supplied by a network packet. */
    if(query && !id && Q9X_PbGet32(pb,Q9_NET_OP)==Q9_MODULE_DIGEST) {
        if(!pinned || !bench || state==Q9_PING_OFFLINE) return Q9_ERR_NOTRDY;
        Q9X_PbPut32(pb,Q9_NET_STATE,Q9_PING_DONE);
        Q9X_PbPut32(pb,Q9_NET_ADDRESS,bench);
        Q9X_PbPut16(pb,Q9_NET_LENGTH,sizeof digest);
        memcpy(pb+Q9_NET_DATA,digest,sizeof digest);
        return 0;
    }
#endif
    if(!id) {
        if(state==Q9_PING_PENDING) return Q9_ERR_EAGAIN;
        if(state==Q9_PING_OFFLINE) return Q9_ERR_NOTRDY;
        uint32_t op=query?Q9X_PbGet32(pb,Q9_NET_OP):Q9_GATEWAY;
        unsigned len=query?Q9X_PbGet16(pb,Q9_NET_LENGTH):0;
        if(query && op==Q9_ECHO_HOST) {
            if(len || !Q9X_PbGet32(pb,Q9_NET_ADDRESS) || Q9X_PbGet16(pb,Q9_NET_PORT))
                return Q9_ERR_PARAM;
        } else if(query && (!op || op>Q9_RESOLVE || len>Q9_NET_CAP ||
           (op==Q9_RESOLVE && (!len || len>253)) ||
           (op==Q9_STREAM && (!len || len>Q9_TCP_MSS)) ||
           (op!=Q9_RESOLVE && !Q9X_PbGet16(pb,Q9_NET_PORT)))) return Q9_ERR_PARAM;
        if(op==Q9_RESOLVE)
            for(unsigned i=0;i<len;i++) if(!pb[Q9_NET_DATA+i]) return Q9_ERR_PARAM;
        memset(&job,0,sizeof job);
        job.owner=caller->id;
        job.op=op;
        if(query) {
            job.address=Q9X_PbGet32(pb,Q9_NET_ADDRESS);
#ifdef Q9_NETCHECK_SERIAL
            if(!job.address && op!=Q9_RESOLVE && Q9X_PbGet16(pb,Q9_NET_PORT)==9000)
                job.address=bench;
#endif
            job.port=Q9X_PbGet16(pb,Q9_NET_PORT);
            job.length=len;
            memcpy(job.bytes,pb+Q9_NET_DATA,len);
        }
        if(!++ticket) ++ticket;
        job.ticket=ticket;
        rtt=0;
        state=Q9_PING_PENDING;
    } else if(id!=ticket || caller->id!=job.owner || query!=(job.op!=Q9_GATEWAY))
        return Q9_ERR_EAGAIN;
    Q9X_PbPut32(pb,Q9_NET_TICKET,ticket);
    Q9X_PbPut32(pb,Q9_NET_STATE,state);
    Q9X_PbPut32(pb,Q9_NET_RTT,rtt);
    if(query && state==Q9_PING_DONE) {
        Q9X_PbPut32(pb,Q9_NET_ADDRESS,job.address);
        Q9X_PbPut16(pb,Q9_NET_LENGTH,job.length);
        memcpy(pb+Q9_NET_DATA,job.bytes,job.length);
    }
    return 0;
}

/* Single-core gate. Path operations only move bounded data and update
 * state. Never poll the NIC or wait for netd from a file manager call. */
static volatile int polling;
#define Q9_BOUND_SLOTS (Q9_LISTENERS+Q9_UDP_SLOTS)
static uint32_t closing[Q9_TCP_SLOTS],unbinding[Q9_BOUND_SLOTS];

static int path_call(struct q9_net_job *r)
{
    if(dispatch(instance,Q9_NET_PATH_ABI,NULL,r)) return -Q9_ERR_UNKSVC;
    return (int32_t)r->address;
}
static void drain_closes(void)
{
    for(unsigned i=0;i<Q9_TCP_SLOTS+Q9_BOUND_SLOTS;i++) {
        uint32_t *entry=i<Q9_TCP_SLOTS?closing+i:unbinding+(i-Q9_TCP_SLOTS);
        uint32_t flags=Q9X_IrqSave();
        uint32_t id=*entry;
        *entry=0;
        Q9X_IrqRestore(flags);
        if(!id) continue;
        struct q9_net_job r={.op=i<Q9_TCP_SLOTS?Q9_CONN_RELEASE:NET_UNBIND,
                             .owner=id,.address=id};
        path_call(&r);
    }
}
int q9_socket_path(struct q9_net_job *r,void *param)
{
    uint32_t flags=Q9X_IrqSave();
    int rc=-Q9_ERR_NOTRDY;
    if(r && r->op==NET_CHECK_PACKET) {
        rc=param && Q9X_ProcessOwns(Q9X_g.sched.current,(uintptr_t)param,sizeof(struct q9_datagram))?0:-Q9_ERR_PARAM;
    } else if(param && !Q9X_ProcessOwns(Q9X_g.sched.current,(uintptr_t)param,sizeof(struct q9_socket_info))) {
        rc=-Q9_ERR_PARAM;
    } else if(!r) {
        rc=param?0:-Q9_ERR_PARAM;
    } else if(state!=Q9_PING_OFFLINE && dispatch) {
        if(r->op==Q9_CONN_RELEASE || r->op==NET_UNBIND) {
            int stream=r->op==Q9_CONN_RELEASE;
            unsigned count=stream?Q9_TCP_SLOTS:Q9_BOUND_SLOTS;
            uint32_t *queue=stream?closing:unbinding;
            rc=-Q9_ERR_FULL;
            for(unsigned i=0;i<count;i++) if(!queue[i]) {
                queue[i]=stream?r->address:r->owner;
                rc=0;break;
            }
        } else if(polling) rc=-Q9_ERR_EAGAIN;
        else {
            /* A just-closed system path number may already be reused. */
            if(r->op==NET_BIND || r->op==NET_ACCEPT || r->op==NET_LISTEN ||
               (r->op>=NET_UDP_BIND && r->op<=NET_UDP_POLL))
                for(unsigned i=0;i<Q9_BOUND_SLOTS;i++) if(unbinding[i]==r->owner) {
                    Q9X_IrqRestore(flags);return -Q9_ERR_EAGAIN;
                }
            if(r->op==NET_BIND && r->rtt) {
                r->rtt=0;
#ifdef Q9_NETCHECK_SERIAL
                r->rtt=bench;
#endif
                if(!r->rtt) { Q9X_IrqRestore(flags);return -Q9_ERR_NOTRDY; }
            }
            if(r->op==Q9_CONN_OPEN) r->ticket=++serial;
            rc=path_call(r);
        }
    }
    Q9X_IrqRestore(flags);
    return rc;
}
static uint32_t worker_sleep(unsigned ticks)
{
    uint8_t pb[Q9X_PB_MAXSIZE]={0};
    Q9X_PbPut16(pb,Q9X_PB_CODE,Q9_SVC_SLEEP);
    Q9X_PbPut16(pb,Q9X_PB_EDITION,Q9X_SVC_EDITION);
    Q9X_PbPut32(pb,Q9X_PB_PARAMSIZE,sizeof pb);
    Q9X_PbPut32(pb,Q9X_SLEEP_TICKS,ticks);
    return Q9X_SvcFromSystem(pb);
}
static uint32_t worker(void *arg)
{
    (void)arg;
    unsigned delay=1;
    for(;;) {
        if(state==Q9_PING_OFFLINE) {
            /* Sleep with the service offline. Never hold IRQ exclusion
             * during association or DHCP. */
            uint32_t error=worker_sleep(0x80000000U | (delay<<8));
            if(error) return error;
            if(q9_net_recover(&net,dispatch,instance)) {
                delay=q9_net_backoff(delay);
                continue;
            }
            delay=1;
            state=Q9_PING_DONE;
        }
        polling=1;
        drain_closes();
        service_streams();
        struct q9_net_job *active=state==Q9_PING_PENDING?&job:NULL;
        int result=dispatch(instance,Q9_NET_ABI,NULL,active);
        uint32_t flags=Q9X_IrqSave();
        polling=0;
        if(result==Q9_PING_OFFLINE) {
            state=Q9_PING_OFFLINE;
            memset(slots,0,sizeof slots);
            memset(&job,0,sizeof job);
            memset(closing,0,sizeof closing);
            memset(unbinding,0,sizeof unbinding);
#ifdef Q9_NETCHECK_SERIAL
            bench=pinned=0;
            terminal_server=NULL;
            memset(terminal_key,0,sizeof terminal_key);
#endif
            Q9X_IrqRestore(flags);
            continue;
        }
        if(active && result!=Q9_PING_PENDING) {
            rtt=job.rtt;
            state=result;
        }
        uint32_t error=worker_sleep(1);
        Q9X_IrqRestore(flags);
        if(error) { state=Q9_PING_OFFLINE;return error; }
    }
}

int q9_net_attach(struct q9a_driver_instance dev,uint32_t (*millis)(void),uint32_t *lease)
{
    uint32_t pc;
    int error=Q9X_ModuleInstantiate("netip",Q9X_MT_SYSTEM,&pc,&instance);
    if(error) return error;
    return q9_net_start_worker(dev,millis,(q9_net_entry)pc,instance,lease);
}

/* With no synchronous lease request the worker handles first link and DHCP
 * via the same path as a reconnect. Coldstart need not wait for a cable. */
int q9_net_start_worker(struct q9a_driver_instance dev,uint32_t (*millis)(void),
                        q9_net_entry entry,void *data,uint32_t *lease)
{
    int error;
    dispatch=entry;
    instance=data;
    net.dev=dev;
    net.millis=millis;
    int startup=lease ? dispatch(instance,Q9_NET_ABI,&net,NULL) : -1;
    uint32_t flags=Q9X_IrqSave();
    state=Q9_PING_OFFLINE;
    error=Q9X_SvcSet(&Q9X_g.svc,Q9X_SVC_USER,Q9_SVC_Q9_PING,
        (uint32_t)exchange,0,Q9X_KERNEL_SERVICE_TAG,Q9X_SVC_EDITION,Q9X_SVC_EDITION);
    if(!error) error=Q9X_SvcSet(&Q9X_g.svc,Q9X_SVC_USER,Q9_SVC_Q9_QUERY,
        (uint32_t)exchange,0,Q9X_KERNEL_SERVICE_TAG,Q9X_SVC_EDITION,Q9X_SVC_EDITION);
    if(!error) error=Q9X_TaskCreateKernel(worker,0,128,16384,"netd",0);
    if(!error && !startup) {
        *lease=net.lease;
        state=Q9_PING_DONE;
    }
    Q9X_IrqRestore(flags);
    return error;
}
