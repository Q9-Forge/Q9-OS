#pragma once
#include "q9sock.h"

#define SNTP_EPOCH 2208988800U
#define SNTP_FLOOR 1704067200U /* 2024 UTC */
#define SNTP_LIMIT 4102444800U /* 2100 UTC */
#define SNTP_HOST "time.google.com"
#define SNTP_PACKET_SIZE 48

static inline void sntp_request(uint8_t *p,uint32_t seconds,uint32_t fraction,uint32_t units)
{
    for (unsigned i=0;i<SNTP_PACKET_SIZE;i++) p[i]=0;
    p[0]=0x23;
    q9_be_put(p+40,4,seconds+SNTP_EPOCH);
    q9_be_put(p+44,4,(uint32_t)(((uint64_t)fraction<<32)/units));
}

/* A single unicast sample for a seconds-only clock. Unsigned subtraction
 * unfolds the 2036 NTP era change into the Q9 Unix epoch. */
static int sntp_decode(const uint8_t *p,unsigned len,const uint8_t *sent,
                       uint32_t now,unsigned elapsed_ms,uint32_t *utc)
{
    if(len!=SNTP_PACKET_SIZE || elapsed_ms>3000 || (p[0]>>6)==3 ||
       ((p[0]&63)!=0x24 && (p[0]&63)!=0x1c) || !p[1] || p[1]>15) return -1;
    for(unsigned i=0;i<8;i++) if(p[24+i]!=sent[i]) return -1;
    uint32_t rx=q9_be_get(p+32,4)-SNTP_EPOCH,tx=q9_be_get(p+40,4)-SNTP_EPOCH;
    uint32_t rf=q9_be_get(p+36,4),tf=q9_be_get(p+44,4);
    if(rx<SNTP_FLOOR || tx>=SNTP_LIMIT || tx<rx || tx-rx>3 ||
       (tx==rx && tf<rf) || (!(tx+SNTP_EPOCH) && !tf) ||
       (!(rx+SNTP_EPOCH) && !rf)) return -1;
    unsigned txms=((uint64_t)tf*1000)>>32,rxms=((uint64_t)rf*1000)>>32;
    unsigned processing=(tx-rx)*1000+txms-rxms;
    if(processing>elapsed_ms+50) return -1;
    unsigned transit=elapsed_ms>processing?(elapsed_ms-processing)/2:0;
    tx+=(txms+transit+500)/1000;
    if(tx>=SNTP_LIMIT || (now>=SNTP_FLOOR && (tx>now?tx-now:now-tx)>300)) return -1;
    *utc=tx;
    return 0;
}
