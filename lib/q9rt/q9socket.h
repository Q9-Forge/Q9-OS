#pragma once
#include "q9rt.h"
#include "q9sock.h"

static inline int q9_socket(unsigned type)
{
    int fd=q9_open("/sock",3);
    if(fd<0) return fd;
    struct q9_socket_info a={.version=1,.size=sizeof a,.type=type};
    int rc=q9_setstat(fd,Q9_SS_SOCKET,&a);
    if(rc<0) { q9_close(fd);return rc; }
    return fd;
}
static inline int q9_socket_control(int fd,unsigned op,uint32_t address,uint16_t port,
                                    uint32_t value,unsigned flags)
{
    struct q9_socket_info a={.version=1,.size=sizeof a,.flags=flags};
    q9_be_put(a.address,4,address);q9_be_put(a.port,2,port);q9_be_put(a.value,4,value);
    return q9_setstat(fd,op,&a);
}
static inline int q9_bind(int fd,uint32_t addr,uint16_t port)
{ return q9_socket_control(fd,Q9_SS_BIND,addr,port,0,0); }
static inline int q9_listen(int fd,unsigned backlog)
{ return q9_socket_control(fd,Q9_SS_LISTEN,0,0,backlog,0); }
static inline int q9_connect(int fd,uint32_t addr,uint16_t port)
{ return q9_socket_control(fd,Q9_SS_CONNECT,addr,port,0,0); }
static inline int q9_accept(int listener)
{
    int fd=q9_socket(Q9_SOCK_STREAM);
    if(fd<0) return fd;
    int rc=q9_socket_control(fd,Q9_SS_ACCEPT,0,0,listener,0);
    if(rc<0) { q9_close(fd);return rc; }
    return fd;
}
static inline int q9_shutdown(int fd)
{ return q9_socket_control(fd,Q9_SS_SHUTDOWN,0,0,0,0); }
