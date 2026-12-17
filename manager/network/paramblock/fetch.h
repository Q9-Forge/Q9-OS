#pragma once
#include "q9query.h"

static int fetch(uint32_t ip,uint8_t *b,unsigned at,unsigned n)
{
    for(unsigned i=0;i<4;i++) b[i]=at>>(24-i*8);
    b[4]=n>>8;b[5]=n;
    int len=q9_query(Q9_DATAGRAM,&ip,9000,b,6,Q9_NET_CAP);
    if(len!=(int)n+4) return 0;
    for(unsigned i=0;i<4;i++) if(b[i]!=(uint8_t)(at>>(24-i*8))) return 0;
    return 1;
}
