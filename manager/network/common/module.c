#include "socket.h"
#include "q9errno.h"
#include "dns.h"
#include "q9k_string.h"

static struct q9_net_service net;
static struct q9_dns_query dns;

static int submit(struct q9_net_job *job)
{
    switch(job->op) {
    case Q9_ECHO_HOST: {
        /* A nonzero length asks for a single request, so the caller can count losses. */
        int rc=q9_net_echo(&net,job->address);
        if(!rc) net.once=job->length!=0;
        return rc;
    }
    case Q9_GATEWAY: return q9_net_ping(&net);
    case Q9_DATAGRAM: return q9_net_udp_query(&net,job->address,job->port,job->bytes,job->length);
    case Q9_STREAM: return q9_net_tcp_query(&net,job->address,job->port,
            net.millis()*250U+job->ticket,job->bytes,job->length);
    case Q9_RESOLVE: return q9_dns_start(&net,&dns,(const char *)job->bytes,
            (uint16_t)(net.millis()^job->ticket));
    default: return -1;
    }
}

static int stream_request(struct q9_net_job *job)
{
    int h=(int)job->address,rc;
    unsigned n=job->length;
    job->length=0;
    /* A socket may have started DHCP. Retry until the lease arrives. */
    if((net.phase==DISCOVER || net.phase==REQUEST) &&
       (job->op==NET_BIND || job->op==Q9_CONN_OPEN ||
        job->op==NET_UDP_BIND || job->op==NET_UDP_SEND)) return -Q9_ERR_EAGAIN;
    switch(job->op) {
    case NET_TCP_STATS: {
        struct q9_tcp_stats info={.version=1};
        q9_be_put(info.syn,4,net.stats.syn);
        q9_be_put(info.duplicate_syn,4,net.stats.duplicate_syn);
        q9_be_put(info.data,4,net.stats.data);
        q9_be_put(info.fast,4,net.stats.fast);
        q9_be_put(info.fin,4,net.stats.fin);
        q9_be_put(info.duplicate_fin,4,net.stats.duplicate_fin);
        q9_be_put(info.probes,4,net.stats.probes);
        memcpy(job->bytes,&info,sizeof info);
        job->length=sizeof info;
        return 0;
    }
    case NET_STATS: {
        struct q9_socket_stats info={.version=1};
        for(unsigned i=0;i<Q9_TCP_SLOTS;i++) {
            const struct q9_tcp *t=&net.streams[i];
            if(t->handle || t->parent || (t->phase!=TCP_UNUSED && t->phase!=TCP_FAILED &&
                                         t->phase!=TCP_DONE)) info.streams++;
        }
        for(unsigned i=0;i<Q9_UDP_SLOTS;i++) if(net.udp[i].owner) info.datagrams++;
        for(unsigned i=0;i<Q9_TCP_LINGER;i++) if(net.linger[i].local_port) info.linger++;
        q9_be_put(info.rx,4,net.stats.rx);
        q9_be_put(info.tx,4,net.stats.tx);
        q9_be_put(info.rx_rate,4,net.stats.rx_rate);
        q9_be_put(info.tx_rate,4,net.stats.tx_rate);
        q9_be_put(info.retransmits,4,net.stats.retransmits);
        q9_be_put(info.drops,4,net.stats.drops);
        q9_be_put(info.recoveries,4,net.stats.recoveries);
        memcpy(job->bytes,&info,sizeof info);
        job->length=sizeof info;
        return 0;
    }
    case NET_UDP_BIND: rc=q9_udp_bind(&net,job->owner,job->address,job->port);break;
    case NET_UDP_SEND: rc=q9_udp_send(&net,job->owner,job->address,job->port,job->bytes,n);break;
    case NET_UDP_RECV: {
        struct q9_udp_packet packet;
        rc=q9_udp_recv(&net,job->owner,&packet);
        if(rc>=0) {
            job->rtt=packet.from;job->port=packet.port;job->length=packet.size;
            memcpy(job->bytes,packet.bytes,packet.size);
        }
        break;
    }
    case NET_BIND:
        rc=q9_stream_bind(&net,job->owner,job->address,job->port,job->rtt);
        break;
    case NET_LISTEN: rc=q9_stream_listen(&net,job->owner,job->port);break;
    case NET_ACCEPT: rc=q9_stream_accept(&net,job->owner);break;
    case NET_UNBIND: q9_udp_close(&net,job->owner);q9_stream_unbind(&net,job->owner);return 0;
    case NET_UDP_POLL:
    case NET_POLL:
    case NET_ENDPOINT:
    case NET_IFINFO: {
        struct q9_socket_info info={.version=1,.size=sizeof info,.flags=1};
        if(!net.lease || !net.iface.prefix) return -Q9_ERR_NOTRDY;
        q9_be_put(info.address,4,net.iface.address);
        q9_be_put(info.gateway,4,net.iface.gateway);
        q9_be_put(info.mask,4,UINT32_MAX<<(32-net.iface.prefix));
        q9_be_put(info.mtu,2,net.mtu?net.mtu:Q9_TCP_MSS+40);
        if(job->op==NET_UDP_POLL) {
            info.flags|=q9_udp_poll(&net,job->owner);
        } else if(job->op==NET_POLL && !h) {
            int pending=q9_stream_pending(&net,job->owner);
            if(pending<0) { rc=pending;break; }
            if(pending) info.flags|=Q9_SOCK_READABLE;
        } else if(job->op!=NET_IFINFO) {
            int status=q9_stream_status(&net,h);
            if(status<0 && (job->op!=NET_POLL || status==Q9_STREAM_BAD)) {
                rc=status;break;
            }
            const struct q9_tcp *t=&net.streams[((unsigned)h-1)%Q9_TCP_SLOTS];
            if(status<0) info.flags|=Q9_SOCK_ERROR|Q9_SOCK_READABLE|Q9_SOCK_WRITABLE;
            if(t->rx.used || t->eof) info.flags|=Q9_SOCK_READABLE;
            if(status>0 && !t->shutdown && t->tx.used<Q9_TCP_BUFFER) info.flags|=Q9_SOCK_WRITABLE;
            if(t->phase==TCP_DONE || t->phase==TCP_TIME_WAIT) info.flags|=Q9_SOCK_FINISHED;
            q9_be_put(info.port,2,t->local_port);
            q9_be_put(info.peer,4,t->remote);
            q9_be_put(info.remote_port,2,t->remote_port);
            q9_be_put(info.value,4,status);
        }
        memcpy(job->bytes,&info,sizeof info);
        job->length=sizeof info;
        return 0;
    }
    case Q9_CONN_OPEN:
        rc=q9_stream_connect(&net,job->address,job->port,net.millis()*250U+job->ticket);
        break;
    case Q9_CONN_STATUS: rc=q9_stream_status(&net,h);break;
    case Q9_CONN_SEND:
        if(n>Q9_NET_CAP) return -Q9_ERR_PARAM;
        rc=q9_stream_write(&net,h,job->bytes,n);
        break;
    case Q9_CONN_RECV:
        if(job->port>Q9_NET_CAP) return -Q9_ERR_PARAM;
        rc=q9_stream_read(&net,h,job->bytes,job->port);
        if(rc>0) job->length=rc;
        break;
    case Q9_CONN_SHUT: rc=q9_stream_shutdown(&net,h);break;
    case Q9_CONN_RELEASE: rc=q9_stream_release(&net,h);break;
    default: return -Q9_ERR_PARAM;
    }
    if(rc>=0) return rc;
    if(rc==Q9_STREAM_AGAIN) return -Q9_ERR_EAGAIN;
    if(rc==Q9_STREAM_BAD) return -Q9_ERR_PARAM;
    if(rc==Q9_STREAM_FULL) return -Q9_ERR_FULL;
    return -Q9_ERR_NOTRDY;
}

int netip_begin(struct q9_net_link *link)
{
    return q9_net_begin(&net,link->dev,link->millis);
}

int netip_entry(void *private,unsigned abi,struct q9_net_link *link,struct q9_net_job *job)
{
    (void)private;
    if((abi==Q9_NET_STREAM_ABI || abi==Q9_NET_PATH_ABI) && job && !link) {
        job->address=stream_request(job);
        return 0;
    }
    if(abi!=Q9_NET_ABI) return -1;
    if(link) {
        int rc=q9_net_configure(&net,link->dev,link->millis);
        if(rc) return rc;
        link->lease=net.lease;
        link->address=net.iface.address;
        link->prefix=net.iface.prefix;
        return 0;
    }
    if(net.phase==DISCOVER || net.phase==REQUEST) {
        q9_net_step(&net);
        return net.phase==OFFLINE ? Q9_PING_OFFLINE : Q9_PING_PENDING;
    }
    if(job && job->ticket) {
        if(job->op==NET_STATS || job->op==NET_IFINFO || job->op==NET_TCP_STATS) {
            job->ticket=0;
            return stream_request(job)<0 ? Q9_PING_TIMEOUT : Q9_PING_DONE;
        }
        if(net.opening || q9_udp_sending(&net)) {
            q9_net_step(&net);
            return net.phase==OFFLINE?Q9_PING_OFFLINE:Q9_PING_PENDING;
        }
        int error=submit(job);
        job->ticket=0;
        if(error) return Q9_PING_TIMEOUT;
    }
    q9_net_step(&net);
    if(net.phase==OFFLINE) return Q9_PING_OFFLINE;
    if(!job || net.phase!=IDLE) return Q9_PING_PENDING;
    if(job->op==Q9_RESOLVE) {
        int rc=q9_dns_finish(&net,&dns,&job->address);
        if(rc>0) return Q9_PING_PENDING;
        net.result=rc;
        job->length=0;
    } else if(!net.result && job->op!=Q9_GATEWAY && job->op!=Q9_ECHO_HOST) {
        if(net.length>Q9_NET_CAP) return Q9_PING_TIMEOUT;
        job->length=net.length;
        memcpy(job->bytes,net.data,job->length);
    }
    if(job->op==Q9_ECHO_HOST) { job->bytes[0]=(uint8_t)net.hops;job->length=1; }
    job->rtt=net.rtt;
    return net.result?Q9_PING_TIMEOUT:Q9_PING_DONE;
}
