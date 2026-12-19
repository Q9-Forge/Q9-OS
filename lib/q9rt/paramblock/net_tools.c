/* Read-only subset used by Q9-Tools NETWORK/ifconfig and NETWORK/netstat. */
#include <stdio.h>
#include <string.h>
#include <SPF/BSD/netdb.h>
#include <SPF/BSD/net/if.h>
#include <SPF/BSD/sys/ioctl.h>
#include <SPF/BSD/sys/sockio.h>
#include "q9socket.h"

static void address(struct sockaddr *dst,const uint8_t *ip)
{
    struct sockaddr_in in={.sin_family=AF_INET};
    memcpy(in.sin_addr.bytes,ip,4);
    memcpy(dst,&in,sizeof in);
}
int ioctl(int fd,int op,char *ptr)
{
    struct ifreq *r=(void *)ptr;
    struct q9_socket_info a;
    if(strcmp(r->ifr_name,"enet0") || q9_getstat(fd,Q9_SS_IFINFO,&a)<0) return -1;
    switch(op) {
    case SIOCGIFADDR: address(&r->ifr_addr,a.address);break;
    case SIOCGIFFLAGS: r->ifr_flags=a.flags;break;
    case SIOCGIFMTU: r->ifr_mtu=q9_be_get(a.mtu,2);break;
    default: return -1;
    }
    return 0;
}
static struct q9_socket_info link;
static unsigned index_route;
struct rtreq *getroutent(void)
{
    static struct rtreq route;
    uint8_t zero[4]={0},subnet[4];
    if(!index_route) {
        int fd=q9_socket(Q9_SOCK_CONTROL);
        if(fd<0) return NULL;
        int rc=q9_getstat(fd,Q9_SS_IFINFO,&link);
        q9_close(fd);
        if(rc<0) return NULL;
        for(unsigned i=0;i<4;i++) subnet[i]=link.address[i]&link.mask[i];
        address(&route.dst,subnet);address(&route.gateway,zero);address(&route.netmask,link.mask);
        route.flags=1;
    } else if(index_route==1 && q9_be_get(link.gateway,4)) {
        address(&route.dst,zero);address(&route.gateway,link.gateway);address(&route.netmask,zero);
        route.flags=3;
    } else return NULL;
    index_route++;
    return &route;
}
void endroutent(void) { index_route=0; }

static int snapshot(int fd,unsigned code,void *info)
{
    int rc;
    for(unsigned i=0;i<50;i++) {
        rc=q9_getstat(fd,code,info);
        if(rc!=-Q9_ERR_EAGAIN || q9_sleep(2)) break;
    }
    return rc;
}
int getnetstats(struct netstats *out)
{
    if(!out) return -1;
    int fd=q9_socket(Q9_SOCK_CONTROL);
    if(fd<0) return -1;
    struct q9_socket_stats a;
    struct q9_tcp_stats t;
    int rc=snapshot(fd,Q9_SS_NETSTATS,&a);
    out->has_tcp=!rc && !snapshot(fd,Q9_SS_TCPSTATS,&t) && t.version==1;
    if(q9_close(fd) || rc || a.version!=1) return -1;
    if(out->has_tcp) {
        out->syn=q9_be_get(t.syn,4);out->duplicate_syn=q9_be_get(t.duplicate_syn,4);
        out->data=q9_be_get(t.data,4);out->fast=q9_be_get(t.fast,4);
        out->fin=q9_be_get(t.fin,4);out->duplicate_fin=q9_be_get(t.duplicate_fin,4);
        out->probes=q9_be_get(t.probes,4);
    }
    out->streams=a.streams;out->datagrams=a.datagrams;out->linger=a.linger;
    out->rx=q9_be_get(a.rx,4);out->tx=q9_be_get(a.tx,4);
    out->rx_rate=q9_be_get(a.rx_rate,4);out->tx_rate=q9_be_get(a.tx_rate,4);
    out->retransmits=q9_be_get(a.retransmits,4);
    out->drops=q9_be_get(a.drops,4);
    out->recoveries=q9_be_get(a.recoveries,4);
    return 0;
}
