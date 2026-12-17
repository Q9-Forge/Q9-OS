#pragma once
#include <stdint.h>
#include "q9net.h"

/* /sock GetStat and SetStat. All multibyte fields use network order. */
enum { Q9_SS_SOCKET=0x7300, Q9_SS_BIND, Q9_SS_LISTEN, Q9_SS_ACCEPT,
       Q9_SS_CONNECT, Q9_SS_SHUTDOWN, Q9_SS_IFINFO, Q9_SS_ENDPOINT, Q9_SS_POLL,
       Q9_SS_SENDTO,Q9_SS_RECVFROM,Q9_SS_NETSTATS,Q9_SS_TCPSTATS };
struct q9_datagram { uint8_t address[4],port[2],length[2],data[Q9_NET_CAP]; };
enum { Q9_SOCK_STREAM=1, Q9_SOCK_CONTROL=2, Q9_SOCK_DGRAM=3, Q9_SOCK_PAIRED=1, Q9_SOCK_FINISHED=2,
       Q9_SOCK_READABLE=4, Q9_SOCK_WRITABLE=8, Q9_SOCK_ERROR=16 };
struct q9_socket_info {
    uint8_t version,size,type,flags;
    uint8_t address[4],port[2],peer[4],remote_port[2];
    uint8_t gateway[4],mask[4],mtu[2],value[4],reserved[2];
};
_Static_assert(sizeof(struct q9_socket_info)==32,"socket status layout");
static inline unsigned q9_sock_size(unsigned code)
{
    if(code<Q9_SS_SOCKET || code>Q9_SS_TCPSTATS) return 0;
    return code==Q9_SS_SENDTO || code==Q9_SS_RECVFROM ?
        sizeof(struct q9_datagram) : sizeof(struct q9_socket_info);
}
/* Same validated GetStat footprint as IFINFO. Counters wrap modulo 2^32. */
struct q9_socket_stats {
    uint8_t version,streams,datagrams,linger;
    uint8_t rx[4],tx[4],retransmits[4],drops[4],rx_rate[4],tx_rate[4],recoveries[4];
};
_Static_assert(sizeof(struct q9_socket_stats)==sizeof(struct q9_socket_info),"stats layout");
struct q9_tcp_stats {
    uint8_t version,reserved[3];
    uint8_t syn[4],duplicate_syn[4],data[4],fast[4],fin[4],duplicate_fin[4],probes[4];
};
_Static_assert(sizeof(struct q9_tcp_stats)==sizeof(struct q9_socket_info),"TCP stats layout");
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
