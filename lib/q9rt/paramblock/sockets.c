/* The descriptor is the Q9 path. No per-process socket table to reconcile
 * after a dup, fork or close. Only the user-side wrappers sleep. */
#include "SPF/BSD/netinet/in.h"
#include "SPF/BSD/sys/select.h"
#include "SPF/BSD/unistd.h"
#include "SPF/BSD/errno.h"
#include "q9socket.h"
#include "q9net.h"

#ifndef Q9_BSD_STATE
int errno;
#endif
static int result(int value)
{
    if(value>=0) return value;
    errno=-value;
    return -1;
}
int socket(int family,int type,int protocol)
{
    if(family!=AF_INET) return result(-EINVAL);
    if(type==SOCK_STREAM && (!protocol || protocol==IPPROTO_TCP))
        return result(q9_socket(Q9_SOCK_STREAM));
    if(type==SOCK_DGRAM && (!protocol || protocol==IPPROTO_UDP))
        return result(q9_socket(Q9_SOCK_DGRAM));
    return result(-EINVAL);
}
static int address_op(int fd,const struct sockaddr *sa,socklen_t len,int active)
{
    struct sockaddr_in a;
    if(!sa || len<sizeof a) return result(-EINVAL);
    memcpy(&a,sa,sizeof a);
    if(a.sin_family!=AF_INET || (active && !a.sin_port)) return result(-EINVAL);
    int rc;
    do {
        uint32_t addr=ntohl(a.sin_addr.s_addr);
        rc=active?q9_connect(fd,addr,ntohs(a.sin_port)):q9_bind(fd,addr,ntohs(a.sin_port));
    } while(rc==-EAGAIN && !q9_sleep(2));
    return result(rc);
}
int bind(int fd,const struct sockaddr *sa,socklen_t len)
{ return address_op(fd,sa,len,0); }
int listen(int fd,int backlog)
{
    if(backlog<0) return result(-EINVAL);
    if(!backlog) backlog=1;
    if(backlog>SOMAXCONN) backlog=SOMAXCONN;
    int rc;
    do rc=q9_listen(fd,backlog); while(rc==-EAGAIN && !q9_sleep(2));
    return result(rc);
}
static int endpoint(int fd,struct q9_socket_info *info)
{
    int rc;
    do rc=q9_getstat(fd,Q9_SS_ENDPOINT,info); while(rc==-EAGAIN && !q9_sleep(2));
    return result(rc);
}
int connect(int fd,const struct sockaddr *sa,socklen_t len)
{
    if(address_op(fd,sa,len,1)<0) return -1;
    struct q9_socket_info info;
    while(!endpoint(fd,&info)) {
        if(q9_be_get(info.value,4)) return 0;
        if(q9_sleep(2)<0) return result(-EAGAIN);
    }
    return -1;
}
int accept(int fd,struct sockaddr *sa,socklen_t *len)
{
    if(sa && !len) return result(-EINVAL);
    int client;
    do client=q9_accept(fd); while(client==-EAGAIN && !q9_sleep(2));
    if(client<0) return result(client);
    if(sa) {
        struct q9_socket_info info;
        if(endpoint(client,&info)<0) { q9_close(client);return -1; }
        struct sockaddr_in a={.sin_family=AF_INET};
        memcpy(&a.sin_port,info.remote_port,2);
        memcpy(&a.sin_addr,info.peer,4);
        memcpy(sa,&a,*len<sizeof a?*len:sizeof a);
        *len=sizeof a;
    }
    return client;
}
static ssize_t transfer(int fd,void *data,size_t n,int flags,int write)
{
    if((flags&~MSG_DONTWAIT) || (!data && n)) return result(-EINVAL);
    if(!n) return 0;
    if(n>Q9_NET_CAP) n=Q9_NET_CAP;
    int rc;
    do rc=write?q9_write(fd,data,n):q9_read(fd,data,n);
    while(rc==-EAGAIN && !(flags&MSG_DONTWAIT) && !q9_sleep(2));
    if(!write && rc==-Q9_ERR_EOF) return 0;
    return result(rc);
}
ssize_t send(int fd,const void *data,size_t n,int flags)
{ return transfer(fd,(void *)data,n,flags,1); }
ssize_t recv(int fd,void *data,size_t n,int flags)
{ return transfer(fd,data,n,flags,0); }
ssize_t sendto(int fd,const void *data,size_t n,int flags,const struct sockaddr *sa,socklen_t len)
{
    struct sockaddr_in a;
    struct q9_datagram packet;
    if(!sa || len<sizeof a || (n && !data) || (flags&~MSG_DONTWAIT)) return result(-EINVAL);
    if(n>sizeof packet.data) return result(-ENOBUFS);
    memcpy(&a,sa,sizeof a);
    if(a.sin_family!=AF_INET || !a.sin_port) return result(-EINVAL);
    memcpy(packet.address,&a.sin_addr,4);memcpy(packet.port,&a.sin_port,2);
    q9_be_put(packet.length,2,n);
    if(n) memcpy(packet.data,data,n);
    int rc;
    do rc=q9_setstat(fd,Q9_SS_SENDTO,&packet);
    while(rc==-EAGAIN && !(flags&MSG_DONTWAIT) && !q9_sleep(2));
    return rc<0?result(rc):(ssize_t)n;
}
ssize_t recvfrom(int fd,void *data,size_t n,int flags,struct sockaddr *sa,socklen_t *len)
{
    if((sa && !len) || (n && !data) || (flags&~MSG_DONTWAIT)) return result(-EINVAL);
    struct q9_datagram packet;
    int rc;
    do rc=q9_getstat(fd,Q9_SS_RECVFROM,&packet);
    while(rc==-EAGAIN && !(flags&MSG_DONTWAIT) && !q9_sleep(2));
    if(rc<0) return result(rc);
    unsigned size=q9_be_get(packet.length,2);
    if(size>sizeof packet.data) return result(-EINVAL);
    if(sa) {
        struct sockaddr_in a={.sin_family=AF_INET};
        memcpy(&a.sin_addr,packet.address,4);memcpy(&a.sin_port,packet.port,2);
        memcpy(sa,&a,*len<sizeof a?*len:sizeof a);
        *len=sizeof a;
    }
    if(n>size) n=size;
    if(n) memcpy(data,packet.data,n);
    return (ssize_t)n;
}
int shutdown(int fd,int how)
{
    if(how!=SHUT_WR) return result(-EINVAL);
    int rc;
    do rc=q9_shutdown(fd); while(rc==-EAGAIN && !q9_sleep(2));
    return result(rc);
}
int close(int fd) { return result(q9_close(fd)); }

static uint32_t millis(void)
{
    uint32_t sec,ticks;
    if(q9_time(&sec,&ticks)<0 || !(ticks>>16)) return 0;
    return sec*1000U+(ticks&65535U)*1000U/(ticks>>16);
}
int select(int count,fd_set *rd,fd_set *wr,fd_set *ex,struct timeval *timeout)
{
    if(count<0 || count>FD_SETSIZE) return result(-EINVAL);
    uint32_t start=0,limit=0;
    if(timeout) {
        if(timeout->tv_sec<0 || timeout->tv_sec>2147482 ||
           timeout->tv_usec<0 || timeout->tv_usec>=1000000) return result(-EINVAL);
        limit=timeout->tv_sec*1000U+(timeout->tv_usec+999)/1000;
        start=millis();
    }
    for(;;) {
        fd_set r={0},w={0},e={0};
        int ready=0;
        for(int i=0;i<count;i++) {
            int read=rd && FD_ISSET(i,rd),write=wr && FD_ISSET(i,wr);
            int except=ex && FD_ISSET(i,ex);
            if(!read && !write && !except) continue;
            struct q9_socket_info a;
            int rc=q9_getstat(i,Q9_SS_POLL,&a);
            if(rc==-EAGAIN) continue;
            if(rc<0) return result(rc);
            if(read && (a.flags&Q9_SOCK_READABLE)) { FD_SET(i,&r);ready++; }
            if(write && (a.flags&Q9_SOCK_WRITABLE)) { FD_SET(i,&w);ready++; }
            if(except && (a.flags&Q9_SOCK_ERROR)) { FD_SET(i,&e);ready++; }
        }
        if(ready || (timeout && millis()-start>=limit)) {
            if(rd) *rd=r;
            if(wr) *wr=w;
            if(ex) *ex=e;
            return ready;
        }
        int rc=q9_sleep(2);
        if(rc<0) return result(rc);
    }
}
