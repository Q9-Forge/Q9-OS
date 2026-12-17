#include "socket.h"
#include "q9errno.h"
#include "dns.h"
#include "q9k_string.h"

static struct q9_net_service net;
static struct q9_dns_query dns;

static int submit(struct q9_net_job *job)
{
    switch(job->op) {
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
    switch(job->op) {
    case NET_BIND:
        rc=q9_stream_bind(&net,job->owner,job->address,job->port,job->rtt);
        break;
    case NET_LISTEN: rc=q9_stream_listen(&net,job->owner,job->port);break;
    case NET_ACCEPT: rc=q9_stream_accept(&net,job->owner);break;
    case NET_UNBIND: q9_stream_unbind(&net,job->owner);return 0;
    case NET_ENDPOINT:
    case NET_IFINFO: {
        struct q9_socket_info info={.version=1,.size=sizeof info,.flags=1};
        if(!net.lease || !net.iface.prefix) return -Q9_ERR_NOTRDY;
        q9_be_put(info.address,4,net.iface.address);
        q9_be_put(info.gateway,4,net.iface.gateway);
        q9_be_put(info.mask,4,UINT32_MAX<<(32-net.iface.prefix));
        q9_be_put(info.mtu,2,net.mtu?net.mtu:Q9_TCP_MSS+40);
        if(job->op==NET_ENDPOINT) {
            int status=q9_stream_status(&net,h);
            if(status<0) { rc=status;break; }
            const struct q9_tcp *t=&net.streams[((unsigned)h-1)%Q9_TCP_SLOTS];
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

int netip_entry(void *private,unsigned abi,struct q9_net_link *link,struct q9_net_job *job)
{
    (void)private;
    if((abi==Q9_NET_STREAM_ABI || abi==Q9_NET_PATH_ABI) && job && !link) {
        job->address=stream_request(job);
        return 0;
    }
    if(abi!=Q9_NET_ABI) return -1;
    if(link) {
        net.dev=link->dev;
        net.millis=link->millis;
        int64_t mtu=q9a_driver_call(&net.dev,Q9D_NET_MTU,0,0);
        net.mtu=mtu>=480 && mtu<=1500?(unsigned)mtu:0;
        if(q9a_driver_call(&net.dev,Q9D_STATUS,(uintptr_t)net.mac,sizeof net.mac)) return -1;
        q9_net_start(&net);
        while(net.phase==DISCOVER || net.phase==REQUEST) q9_net_step(&net);
        if(net.phase!=IDLE) return net.result ? net.result : -1;
        link->lease=net.lease;
        link->address=net.iface.address;
        link->prefix=net.iface.prefix;
        return 0;
    }
    if(job && job->ticket) {
        if(net.opening) {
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
    if(!net.result && job->op==Q9_RESOLVE) {
        net.result=q9_dns_finish(&net,&dns,&job->address);
        job->length=0;
    } else if(!net.result && job->op!=Q9_GATEWAY) {
        job->length=net.length;
        memcpy(job->bytes,net.data,job->length);
    }
    job->rtt=net.rtt;
    return net.result?Q9_PING_TIMEOUT:Q9_PING_DONE;
}
