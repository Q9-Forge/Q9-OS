#pragma once
#include <stdint.h>

/* /sock GetStat and SetStat. All multibyte fields use network order. */
enum { Q9_SS_SOCKET=0x7300, Q9_SS_BIND, Q9_SS_LISTEN, Q9_SS_ACCEPT,
       Q9_SS_CONNECT, Q9_SS_SHUTDOWN, Q9_SS_IFINFO, Q9_SS_ENDPOINT };
enum { Q9_SOCK_STREAM=1, Q9_SOCK_CONTROL=2, Q9_SOCK_PAIRED=1, Q9_SOCK_FINISHED=2 };
struct q9_socket_info {
    uint8_t version,size,type,flags;
    uint8_t address[4],port[2],peer[4],remote_port[2];
    uint8_t gateway[4],mask[4],mtu[2],value[4],reserved[2];
};
_Static_assert(sizeof(struct q9_socket_info)==32,"socket status layout");
static inline uint32_t q9_be_get(const uint8_t *p,unsigned n)
{
    uint32_t v=0;
    while(n--) v=v*256+*p++;
    return v;
}
static inline void q9_be_put(uint8_t *p,unsigned n,uint32_t v)
{
    while(n) { p[--n]=(uint8_t)v;v>>=8; }
}
