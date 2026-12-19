/* Shared path state and socket operations. The adapter supplies sock_request
 * (including parameter validation) and caller-relative local_path lookup. */
#pragma once
struct socket_state { unsigned type,bound,handle; };

static void socket_close(struct socket_state *p,unsigned id)
{
    if(p->bound || p->handle) {
        struct q9_net_job r={.owner=id,.address=p->handle,.op=p->bound?NET_UNBIND:Q9_CONN_RELEASE};
        (void)sock_request(&r,NULL);
    }
    *p=(struct socket_state){0};
}

/* Byte count or negative OS error. */
static int socket_io(struct socket_state *p,unsigned id,int writing,void *buf,unsigned n)
{
    if(!p->handle) return -Q9_ERR_BMODE;
    struct q9_net_job r={.owner=id,.address=p->handle};
    if(!n) return 0;
    if(n>Q9_NET_CAP) n=Q9_NET_CAP;
    if(writing) {
        r.op=Q9_CONN_SEND;r.length=n;memcpy(r.bytes,buf,n);
    } else { r.op=Q9_CONN_RECV;r.port=n; }
    int rc=sock_request(&r,NULL);
    if(rc<0) return rc;
    if((unsigned)rc>n) return -Q9_ERR_NOTRDY;
    if(!writing) {
        if(!rc) return -Q9_ERR_EOF;
        memcpy(buf,r.bytes,rc);
    }
    return rc;
}

/* Status calls return positive OS errors on the parameter-block ABI. */
static unsigned socket_stat(struct socket_state *p,unsigned id,int get,unsigned code,void *param)
{
    struct q9_net_job r={.owner=id,.address=p->handle};
    if(code==Q9_SS_SENDTO || code==Q9_SS_RECVFROM) {
        if(p->type!=Q9_SOCK_DGRAM) return Q9_ERR_BMODE;
        r.op=NET_CHECK_PACKET;
        if(sock_request(&r,param)) return Q9_ERR_PARAM;
        struct q9_datagram *d=param;
        if(code==Q9_SS_SENDTO && !get) {
            r.op=NET_UDP_SEND;
            r.address=q9_be_get(d->address,4);r.port=q9_be_get(d->port,2);
            r.length=q9_be_get(d->length,2);
            if(r.length>Q9_NET_CAP) return Q9_ERR_PARAM;
            memcpy(r.bytes,d->data,r.length);
            int rc=sock_request(&r,NULL);
            if(rc>=0) p->bound=1;
            return rc<0?-rc:0;
        }
        if(code!=Q9_SS_RECVFROM || !get) return Q9_ERR_BMODE;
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
        if(!get || p->type!=Q9_SOCK_CONTROL) return Q9_ERR_BMODE;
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
    if(get) {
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
