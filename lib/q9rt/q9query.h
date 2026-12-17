#pragma once
#include "q9rt.h"
#include "q9k_svcnum.h"
#include "q9net.h"

/* Synchronous parameter-block client. DNS returns a numeric address,
 * UDP/TCP return bytes in the same buffer. A UDP request must be safe
 * to repeat. TCP expects a short reply followed by a peer FIN. */
static inline int q9_query_ex(unsigned kind,uint32_t *address,uint16_t port,
                           void *buffer,unsigned length,unsigned capacity,uint32_t *rtt)
{
    if(!address || (!buffer && capacity) || length>capacity || length>Q9_NET_CAP)
        return -Q9_ERR_PARAM;
    uint8_t b[Q9_QUERY_SIZE]={0},*data=buffer;
    q9_putle16(b,Q9X_PB_CODE,Q9_SVC_Q9_QUERY);
    q9_putle16(b,Q9X_PB_EDITION,Q9X_SVC_EDITION);
    q9_putle32(b,Q9X_PB_PARAMSIZE,sizeof b);
    q9_putle32(b,Q9_NET_OP,kind);
    q9_putle32(b,Q9_NET_ADDRESS,*address);
    q9_putle16(b,Q9_NET_PORT,port);
    q9_putle16(b,Q9_NET_LENGTH,length);
    for(unsigned i=0;i<length;i++) b[Q9_NET_DATA+i]=data[i];
    for(unsigned i=0;i<1800;i++) {
        unsigned error=q9rt_syscall(b);
        if(error) return -(int)error;
        unsigned state=q9_getle32(b,Q9_NET_STATE);
        if(state==Q9_PING_DONE) {
            unsigned n=q9_getle16(b,Q9_NET_LENGTH);
            if(n>capacity || n>Q9_NET_CAP) return -Q9_ERR_FULL;
            for(unsigned j=0;j<n;j++) data[j]=b[Q9_NET_DATA+j];
            if(rtt) *rtt=q9_getle32(b,Q9_NET_RTT);
            *address=q9_getle32(b,Q9_NET_ADDRESS);
            return (int)n;
        }
        if(state!=Q9_PING_PENDING || q9_sleep(2)<0) break;
    }
    return -Q9_ERR_NOTRDY;
}

static inline int q9_query(unsigned kind,uint32_t *address,uint16_t port,
                           void *buffer,unsigned length,unsigned capacity)
{
    return q9_query_ex(kind,address,port,buffer,length,capacity,0);
}
