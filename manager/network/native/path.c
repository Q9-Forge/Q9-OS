/* Native path adapter. One query in flight per interface, owned by a path.
 * Only the manager copies jobs into resident storage. No user pointers. */
#include "q9filejob.h"
#include "q9errno.h"
#include "q9wifi_profile.h"
#include "q9wifi_files.h"
#include "q9wifi_scan.h"
#include "../common/socket.h"
#include "../common/recovery.h"
#include <string.h>
extern int netip_entry(void *,unsigned,struct q9_net_link *,struct q9_net_job *);
static struct q9_net_link link;
static struct q9_net_job job;
static unsigned joining,surveying; /* path plus one that owns the radio, or its survey */
static unsigned online,owner,serial,phase,started,last_poll;
/* Link care. A lost link or lease is restored in the background. While online,
 * the gateway is asked now and then, because an access point can forget a
 * station without telling it. Only a gateway that has answered before counts. */
enum { MS=1000, FIRST_RETRY=1, WATCH_INTERVAL=20, WATCH_LIMIT=3, FRUITLESS_LIMIT=2 };
static struct q9_net_job watch;
static unsigned watching,silent,answered;
static unsigned recovering,insist,fruitless,backoff=FIRST_RETRY;
static uint32_t retry_from,watch_from;
static struct q9_local_manager_config manager;
/* Wi-Fi firmware and keys change the radio for every user: superuser only. */
static int privileged(const struct q9a_rfm_job *j) { return (j->owner>>16)==0; }
static unsigned local_path(unsigned fd)
{
    return manager.resolve?manager.resolve(manager.context,fd):0;
}
/* A listener can be the first network user after boot. */
static int start_link(void)
{
    if(q9a_driver_call(&link.dev,Q9D_CONNECTED,0,0)!=1) return -Q9_ERR_NOTRDY;
    if(!online) {
        if(netip_begin(&link)) return -Q9_ERR_NOTRDY;
        online=1;
        recovering=watching=silent=answered=0;
        watch_from=link.millis();
    }
    return 0;
}
/* A radio link that yields no working network twice in a row is not worth
 * keeping. Neither is one whose gateway fell silent. */
static void went_offline(uint32_t now,int dead)
{
    online=recovering=watching=0;
    retry_from=now;
    if(dead || ++fruitless>=FRUITLESS_LIMIT) { insist=1;fruitless=0; }
}
/* One bounded step per call. The driver decides whether it still has a
 * network to return to, and refuses while a command configures the radio. */
static void recover(uint32_t now)
{
    if(joining || (!recovering && now-retry_from<backoff*MS)) return;
    int rc=(int)q9a_driver_call(&link.dev,Q9D_RECONNECT,insist,0);
    recovering=rc==-Q9_ERR_EAGAIN;
    if(recovering || !rc) insist=0;
    if(recovering) return;
    if(!rc && !start_link()) return;
    retry_from=now;
    backoff=q9_net_backoff(backoff);
}
/* Returns nonzero when the gateway has been silent for too long. */
static int watched(int result,uint32_t now)
{
    if(result==Q9_PING_PENDING) return 0;
    watching=0;
    watch_from=now;
    if(result==Q9_PING_DONE) {
        answered=1;silent=fruitless=0;
        backoff=FIRST_RETRY;
        return 0;
    }
    return answered && ++silent>=WATCH_LIMIT;
}
static int sock_request(struct q9_net_job *r,void *param)
{
    /* Payload size and direction have already been checked at the job boundary. */
    if(param) return 0;
    if(!r) return -Q9_ERR_NOTRDY;
    if((r->op==NET_BIND || r->op==Q9_CONN_OPEN) && r->rtt) return -Q9_ERR_PARAM;
    if(!online) {
        if(r->op!=NET_BIND && r->op!=Q9_CONN_OPEN && r->op!=NET_UDP_BIND &&
           r->op!=NET_UDP_SEND) return -Q9_ERR_NOTRDY;
        if(start_link()) return -Q9_ERR_NOTRDY;
        return -Q9_ERR_EAGAIN;
    }
    r->ticket=++serial;
    if(netip_entry(NULL,Q9_NET_PATH_ABI,NULL,r)) return -Q9_ERR_NOTRDY;
    return (int32_t)r->address;
}
#include "../common/socket_path.h"
static struct socket_state sockets[32];
static uint32_t millis(void)
{
    return (uint32_t)q9a_driver_call(&link.dev,Q9D_MILLIS,0,0);
}
static void poll_service(void)
{
    if(!link.dev.entry) return;
    uint32_t now=millis();
    if(now==last_poll) return;
    last_poll=now;
    if(!online) { recover(now);return; }
    int busy=phase==Q9_PING_PENDING;
    if(!busy && !watching && now-watch_from>=WATCH_INTERVAL*MS) {
        if(!++serial) serial++;
        watch=(struct q9_net_job){.op=Q9_GATEWAY,.ticket=serial};
        watching=1;
    }
    /* A query that arrives during a gateway check waits for its turn. */
    int checking=watching;
    int result=netip_entry(NULL,Q9_NET_ABI,NULL,checking?&watch:busy?&job:NULL);
    if(busy && (!checking || result==Q9_PING_OFFLINE)) phase=result;
    if(result==Q9_PING_OFFLINE) went_offline(now,0);
    else if(checking && watched(result,now)) {
        if(busy) phase=Q9_PING_OFFLINE;
        went_offline(now,1);
    }
    if(!owner && phase!=Q9_PING_PENDING) phase=Q9_PING_DONE;
    if(owner && now-started>60000 && phase!=Q9_PING_PENDING) owner=0;
}
static int request(struct q9a_rfm_job *j)
{
    if(j->data_size!=sizeof job || !j->data) return -Q9_ERR_PARAM;
    if(owner || phase==Q9_PING_PENDING) return -Q9_ERR_EVBUSY;
    struct q9_net_job input;
    memcpy(&input,j->data,sizeof input);
    if(input.op!=Q9_GATEWAY && input.op!=Q9_ECHO_HOST && input.op!=Q9_RESOLVE &&
       input.op!=NET_STATS && input.op!=NET_IFINFO && input.op!=NET_TCP_STATS) return -Q9_ERR_UNKSVC;
    if(input.op==Q9_RESOLVE && (!input.length || input.length>253)) return -Q9_ERR_PARAM;
    if(start_link()) return -Q9_ERR_NOTRDY;
    memset(&job,0,sizeof job);
    job.op=input.op;
    if(input.op==Q9_RESOLVE) memcpy(job.bytes,input.bytes,input.length);
    if(input.op==Q9_ECHO_HOST) { job.address=input.address;job.length=input.length; }
    if(!++serial) serial++;
    job.ticket=serial;
    phase=Q9_PING_PENDING;
    owner=j->path+1;
    started=millis();
    return sizeof job;
}
static void close_path(unsigned path)
{
    if(joining==path+1) {
        (void)q9a_driver_call(&link.dev,Q9D_CONTROL,0,0);
        joining=0;
    }
    if(surveying==path+1) surveying=0;
    socket_close(&sockets[path],path+1);
    if(owner==path+1) owner=0;
}
static int operation(struct q9a_rfm_job *j)
{
    if(j->operation==Q9R_CLOSE_MASK) {
        for(unsigned i=0;i<32;i++) if(j->value&(1U<<i)) close_path(i);
        return 0;
    }
    if(j->path>=32) return -Q9_ERR_PARAM;
    struct socket_state *p=&sockets[j->path];
    unsigned id=j->path+1;
    if(j->operation==Q9R_STATUS || j->operation==Q9R_SETSTAT) {
        /* IOMAN supplies the input size in value. Return zero on success. */
        j->value=0;
        if((j->argument==Q9_SS_WIFI_CHUNK || j->argument==Q9_SS_WIFI_PROFILE) && !privileged(j))
            return -Q9_ERR_PERMIT;
        if(j->argument==Q9_SS_WIFI_SCAN) {
            if(!j->data || j->data_size!=sizeof(struct q9_wifi_scan) || p->type) return -Q9_ERR_PARAM;
            int start=j->operation==Q9R_SETSTAT;
            if(joining || (surveying && surveying!=id)) return -Q9_ERR_EVBUSY;
            if(!start && !surveying) return -Q9_ERR_NOTRDY;
            int rc=(int)q9a_driver_call(&link.dev,start?Q9D_CONTROL:Q9D_STATUS,(uintptr_t)j->data,j->data_size);
            surveying=!rc || rc==-Q9_ERR_EAGAIN?id:0;
            return !rc || rc==-Q9_ERR_EAGAIN || rc==-Q9_ERR_EVBUSY || rc==-Q9_ERR_NOTRDY?rc:-Q9_WIFI_SCAN_FAILED;
        }
        if((j->argument==Q9_SS_WIFI_CHUNK || j->argument==Q9_SS_WIFI_PROFILE) && surveying && surveying!=id)
            return -Q9_ERR_EVBUSY;
        if(j->argument==Q9_SS_WIFI_CHUNK && j->operation==Q9R_SETSTAT) {
            if(joining) return -Q9_ERR_EVBUSY;
            if(!j->data || j->data_size!=sizeof(struct q9_wifi_chunk) || p->type || online)
                return -Q9_ERR_PARAM;
            int rc=q9a_driver_call(&link.dev,Q9D_WRITE_RECORD,(uintptr_t)j->data,j->data_size);
            if(rc==-Q9_ERR_EAGAIN) return rc;
            return rc?-Q9_ERR_NOTRDY:0;
        }
        if(j->argument==Q9_SS_WIFI_PROFILE) {
            if(!j->data || j->data_size!=Q9_PROFILE_SIZE || p->type || owner) return -Q9_ERR_PARAM;
            unsigned op=j->operation==Q9R_STATUS?Q9D_STATUS:Q9D_CONTROL;
            if(joining && (joining!=id || op!=Q9D_CONTROL)) return -Q9_ERR_EVBUSY;
            int rc=q9a_driver_call(&link.dev,op,(uintptr_t)j->data,j->data_size);
            joining=rc==-Q9_ERR_EAGAIN ? id : 0;
            if(rc==-Q9_ERR_EAGAIN) return rc;
            return rc?-Q9_ERR_NOTRDY:0;
        }
        if(!j->data || j->data_size!=q9_sock_size(j->argument)) return -Q9_ERR_PARAM;
        if(owner==id) return -Q9_ERR_EVBUSY;
        return -(int)socket_stat(p,id,j->operation==Q9R_STATUS,j->argument,j->data);
    }
    if(p->type && (j->operation==Q9R_WRITE || j->operation==Q9R_READ)) {
        if(j->data_size && !j->data) return -Q9_ERR_PARAM;
        return socket_io(p,id,j->operation==Q9R_WRITE,j->data,j->data_size);
    }
    switch(j->operation) {
    case Q9R_OPEN:
        if(j->mode!=3) return -Q9_ERR_BMODE;
        if(!j->name || j->name[0]!='/') return -Q9_ERR_BPNAM;
        for(unsigned i=1;i<j->name_size;i++) if(j->name[i]=='/') return -Q9_ERR_BPNAM;
        return 0;
    case Q9R_CLOSE:
        close_path(j->path);
        return 0;
    case Q9R_WRITE:return request(j);
    case Q9R_READ: {
        if(j->data_size!=sizeof job || !j->data || owner!=j->path+1) return -Q9_ERR_PARAM;
        poll_service();
        struct q9_net_job reply=job;
        reply.owner=phase;
        memcpy(j->data,&reply,sizeof reply);
        if(phase!=Q9_PING_PENDING) owner=0;
        return sizeof reply;
    }
    default:return -Q9_ERR_UNKSVC;
    }
}
int64_t q9a_driver_dispatch(void *state,uint64_t op,uintptr_t a,uintptr_t n)
{
    (void)state;
    if(op==Q9D_START && a && n==sizeof(struct q9_local_manager_config)) {
        const struct q9_local_manager_config *config=(void *)a;
        if(config->abi!=Q9_LOCAL_MANAGER_ABI || !config->driver.entry) return -1;
        manager=*config;
        link.dev=config->driver;link.millis=millis;
        return 0;
    }
    if(op==Q9D_POLL) { poll_service();return 0; }
    if(op==Q9D_FILE_JOB && a && n==sizeof(struct q9a_rfm_job)) {
        struct q9a_rfm_job *j=(void *)a;
        j->result=operation(j);j->done=1;
        return 0;
    }
    return -Q9_ERR_UNKSVC;
}
