#pragma once
#include "service.h"
#include <string.h>
static inline unsigned rd16(const uint8_t *p) { return (unsigned)p[0]<<8|p[1]; }
static inline uint32_t rd32(const uint8_t *p) { return (uint32_t)rd16(p)<<16|rd16(p+2); }
static inline void wr16(uint8_t *p,unsigned v) { p[0]=v>>8;p[1]=v; }
static inline void wr32(uint8_t *p,uint32_t v) { wr16(p,v>>16);wr16(p+2,v); }
static inline unsigned checksum(const uint8_t *p,unsigned n,uint32_t sum)
{
    while(n>=2) { sum+=rd16(p);p+=2;n-=2; }
    if(n) sum+=(unsigned)*p<<8;
    while(sum>>16) sum=(sum&65535)+(sum>>16);
    return (~sum)&65535;
}
static inline void ethernet(uint8_t *f,const uint8_t *dst,const uint8_t *src,unsigned type)
{
    memcpy(f,dst,6);memcpy(f+6,src,6);wr16(f+12,type);
}
static inline void ip_header(uint8_t *p,unsigned len,unsigned proto,uint32_t from,uint32_t to)
{
    p[0]=0x45;wr16(p+2,len);p[8]=64;p[9]=proto;
    wr32(p+12,from);wr32(p+16,to);wr16(p+10,checksum(p,20,0));
}
/* One failed NIC transfer need not invalidate a lease. Only tolerate
 * isolated losses on a device that explicitly confirms a live link.
 * Never replay a possibly transmitted frame here. TCP owns retries. */
static inline int lost_frame(struct q9_net_service *s,unsigned *consecutive)
{
    s->stats.drops++;
    if(!s->lease || ++*consecutive>=4 || q9a_driver_call(&s->dev,Q9D_CONNECTED,0,0)!=1)
        return -1;
    return 0;
}
static inline int transmit(struct q9_net_service *s,const uint8_t *p,unsigned n)
{
    if(q9a_driver_call(&s->dev,Q9D_WRITE,(uintptr_t)p,n))
        return lost_frame(s,&s->write_errors);
    s->write_errors=0;
    s->tx++;s->stats.tx++;s->stats.tx_bytes+=n;
    return 0;
}
static inline unsigned ipv4(const uint8_t *f,unsigned n,unsigned proto)
{
    const uint8_t *p=f+14;
    if(n<34 || rd16(f+12)!=0x800 || p[0]>>4!=4 || p[9]!=proto ||
       (rd16(p+6)&0x3fff)) return 0;
    unsigned h=(p[0]&15)*4;
    if(h<20 || rd16(p+2)<h+8 || rd16(p+2)>n-14 || checksum(p,h,0)) return 0;
    return h;
}

static inline unsigned transport_sum(const uint8_t *ip,const uint8_t *p,unsigned n)
{
    return checksum(p,n,ip[9]+n+rd16(ip+12)+rd16(ip+14)+rd16(ip+16)+rd16(ip+18));
}
