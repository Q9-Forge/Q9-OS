/* Read-only subset used by Q9-Tools NETWORK/ifconfig and NETWORK/netstat. */
#include <stdio.h>
#include <string.h>
#include <SPF/BSD/netdb.h>
#include <SPF/BSD/net/if.h>
#include <SPF/BSD/sys/ioctl.h>
#include <SPF/BSD/sys/sockio.h>
#include "q9socket.h"

int socket(int family,int type,int protocol)
{
    if(family!=AF_INET || type!=SOCK_DGRAM || protocol) return -1;
    return q9_socket(Q9_SOCK_CONTROL);
}
static void address(struct sockaddr *dst,const uint8_t *ip)
{
    struct sockaddr_in in={.sin_family=AF_INET};
    memcpy(in.sin_addr.bytes,ip,4);
    memcpy(dst,&in,sizeof in);
}
char *inet_ntoa(struct in_addr addr)
{
    static char text[16];
    const uint8_t *p=addr.bytes;
    snprintf(text,sizeof text,"%u.%u.%u.%u",p[0],p[1],p[2],p[3]);
    return text;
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
