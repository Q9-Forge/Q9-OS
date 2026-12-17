/* Parameter-block file manager. System path identity survives dup and fork. */
#include "q9io_32.h"
#include "q9fman_32.h"
#include "q9iosvc_32.h"
#include "q9errno.h"
#include "q9path_info.h"
#include "q9endian.h"
#include "q9k_string.h"
#include "../common/socket.h"

extern int sock_request(struct q9_net_job *,void *);
extern uint32_t sock_kcall(void *);
struct sock_path {
    Q9_PathCom com;
    unsigned type,bound,handle;
};
_Static_assert(sizeof(struct sock_path)<=192,"sock descriptor size");

/* Resolve a local listener in the caller's table. Never accept an arbitrary
 * system path number supplied by a program. */
static unsigned local_path(unsigned path)
{
    uint8_t b[Q9_IO_GETPD_REPORT_SIZE]={0};
    struct q9a_path_info info={0};
    q9_putle16(b,Q9_PB_CODE,Q9_IO_GETPD);
    q9_putle16(b,Q9_PB_EDITION,Q9_IO_GETPD_REPORT);
    q9_putle32(b,Q9_PB_PARAM_SIZE,sizeof b);
    q9_putle32(b,Q9_IO_GETPD_PATH,path);
    q9_putle32(b,Q9_IO_GETPD_KIND,Q9A_PATH_LOCAL);
    q9_putle32(b,Q9_IO_GETPD_BUFFER,(uintptr_t)&info);
    return sock_kcall(b)?0:info.system;
}
uint32_t sock_dispatch(void *state,unsigned op,uint8_t *b,void *arg)
{
    (void)state;
    if(op==Q9_FM_ATTACH) return ((Q9_DevList *)arg)->pd_size>=sizeof(struct sock_path)?0:Q9_ERR_PARAM;
    if(op==Q9_FM_DETACH || op==Q9_FM_DUP) return 0;
    struct sock_path *p=arg;
    struct q9_net_job r={.owner=p->com.id,.address=p->handle};
    if(op==Q9_FM_OPEN) {
        if(p->com.mode!=3 || !p->com.name || strlen((char *)p->com.name)!=5) return Q9_ERR_BMODE;
        p->com.state|=Q9_PD_LAST_CLOSE;
        p->handle=p->bound=p->type=0;
        return 0;
    }
    if(op==Q9_FM_CLOSE) {
        if(p->com.open_count || (!p->bound && !p->handle)) return 0;
        r.op=p->bound?NET_UNBIND:Q9_CONN_RELEASE;
        (void)sock_request(&r,NULL);
        return 0;
    }
    if(op==Q9_FM_READ || op==Q9_FM_WRITE) {
        if(!p->handle) return Q9_ERR_BMODE;
        uint8_t *buf=(void *)(uintptr_t)q9_getle32(b,Q9_IO_READ_BUFFER);
        unsigned n=q9_getle32(b,Q9_IO_READ_COUNT);
        if(!n) return 0;
        if(n>Q9_NET_CAP) n=Q9_NET_CAP;
        if(op==Q9_FM_WRITE) {
            r.op=Q9_CONN_SEND;r.length=n;memcpy(r.bytes,buf,n);
        } else { r.op=Q9_CONN_RECV;r.port=n; }
        int rc=sock_request(&r,NULL);
        q9_putle32(b,Q9_IO_READ_COUNT,0);
        if(rc<0) return -rc;
        if((unsigned)rc>n) return Q9_ERR_NOTRDY;
        if(op==Q9_FM_READ) {
            if(!rc) return Q9_ERR_EOF;
            memcpy(buf,r.bytes,rc);
        }
        q9_putle32(b,Q9_IO_READ_COUNT,rc);
        return 0;
    }
    if(op!=Q9_FM_GETSTAT && op!=Q9_FM_SETSTAT) return Q9_ERR_UNKSVC;
    unsigned code=q9_getle16(b,Q9_IO_GETSTAT_CODE);
    void *param=(void *)(uintptr_t)q9_getle32(b,Q9_IO_GETSTAT_PARAM);
    if(code==Q9_SS_SENDTO || code==Q9_SS_RECVFROM) {
        if(p->type!=Q9_SOCK_DGRAM) return Q9_ERR_BMODE;
        r.op=NET_CHECK_PACKET;
        if(sock_request(&r,param)) return Q9_ERR_PARAM;
        struct q9_datagram *d=param;
        if(code==Q9_SS_SENDTO && op==Q9_FM_SETSTAT) {
            r.op=NET_UDP_SEND;
            r.address=q9_be_get(d->address,4);r.port=q9_be_get(d->port,2);
            r.length=q9_be_get(d->length,2);
            if(r.length>Q9_NET_CAP) return Q9_ERR_PARAM;
            memcpy(r.bytes,d->data,r.length);
            int rc=sock_request(&r,NULL);
            if(rc>=0) p->bound=1;
            return rc<0?-rc:0;
        }
        if(code!=Q9_SS_RECVFROM || op!=Q9_FM_GETSTAT) return Q9_ERR_BMODE;
        r.op=NET_UDP_RECV;
        int rc=sock_request(&r,NULL);
        if(rc<0) return -rc;
        if(r.length>Q9_NET_CAP) return Q9_ERR_NOTRDY;
        q9_be_put(d->address,4,r.rtt);q9_be_put(d->port,2,r.port);
        q9_be_put(d->length,2,r.length);
        memcpy(d->data,r.bytes,r.length);
        return 0;
    }
    if(code==Q9_SS_NETSTATS || code==Q9_SS_TCPSTATS) {
        if(op!=Q9_FM_GETSTAT || p->type!=Q9_SOCK_CONTROL) return Q9_ERR_BMODE;
        if(sock_request(NULL,param)) return Q9_ERR_PARAM;
        r.op=code==Q9_SS_NETSTATS?NET_STATS:NET_TCP_STATS;
        int rc=sock_request(&r,NULL);
        if(rc<0) return -rc;
        if(r.length!=sizeof(struct q9_socket_stats)) return Q9_ERR_NOTRDY;
        memcpy(param,r.bytes,r.length);
        return 0;
    }
    if(code<Q9_SS_SOCKET || code>Q9_SS_POLL) return Q9_ERR_UNKSVC;
    if(sock_request(NULL,param)) return Q9_ERR_PARAM;
    struct q9_socket_info a;
    if(op==Q9_FM_GETSTAT) {
        if(!p->type || (code!=Q9_SS_IFINFO && code!=Q9_SS_ENDPOINT && code!=Q9_SS_POLL)) return Q9_ERR_BMODE;
        if(code==Q9_SS_ENDPOINT && !p->handle) return Q9_ERR_BMODE;
        if(code==Q9_SS_POLL && p->type!=Q9_SOCK_DGRAM && !p->handle && !p->bound) return Q9_ERR_BMODE;
        r.op=code==Q9_SS_POLL?NET_POLL:code==Q9_SS_IFINFO?NET_IFINFO:NET_ENDPOINT;
        if(code==Q9_SS_POLL && p->type==Q9_SOCK_DGRAM) r.op=NET_UDP_POLL;
        int rc=sock_request(&r,NULL);
        if(rc<0) return -rc;
        if(r.length!=sizeof a) return Q9_ERR_NOTRDY;
        memcpy(param,r.bytes,sizeof a);
        return 0;
    }
    memcpy(&a,param,sizeof a);
    if(a.version!=1 || a.size!=sizeof a) return Q9_ERR_PARAM;
    if(code==Q9_SS_SOCKET) {
        if(p->type || (a.type!=Q9_SOCK_STREAM && a.type!=Q9_SOCK_CONTROL && a.type!=Q9_SOCK_DGRAM)) return Q9_ERR_PARAM;
        p->type=a.type;
        return 0;
    }
    if(p->type==Q9_SOCK_DGRAM && code==Q9_SS_BIND && !p->bound && !a.flags) {
        r.op=NET_UDP_BIND;r.address=q9_be_get(a.address,4);r.port=q9_be_get(a.port,2);
        int rc=sock_request(&r,NULL);
        if(rc<0) return -rc;
        p->bound=1;
        return 0;
    }
    if(p->type!=Q9_SOCK_STREAM) return Q9_ERR_BMODE;
    unsigned value=q9_be_get(a.value,4);
    if(code==Q9_SS_SHUTDOWN && p->handle) r.op=Q9_CONN_SHUT;
    else if(code==Q9_SS_LISTEN && p->bound) { r.op=NET_LISTEN;r.port=value; }
    else if(!p->bound && !p->handle) {
        if(code==Q9_SS_BIND || code==Q9_SS_CONNECT) {
            r.op=code==Q9_SS_BIND?NET_BIND:Q9_CONN_OPEN;
            r.address=q9_be_get(a.address,4);r.port=q9_be_get(a.port,2);
            if(a.flags&~Q9_SOCK_PAIRED) return Q9_ERR_PARAM;
            r.rtt=a.flags;
        } else if(code==Q9_SS_ACCEPT) {
            r.op=NET_ACCEPT;r.owner=local_path(value);
            if(!r.owner) return Q9_ERR_BPNUM;
        } else return Q9_ERR_BMODE;
    } else return Q9_ERR_BMODE;
    int rc=sock_request(&r,NULL);
    if(rc<0) return -rc;
    if(code==Q9_SS_BIND) p->bound=1;
    if(code==Q9_SS_ACCEPT || code==Q9_SS_CONNECT) p->handle=rc;
    return 0;
}
