#include <assert.h>
#include <stdio.h>
#include "../common/sntp.h"
int main(void)
{
    uint8_t request[SNTP_PACKET_SIZE];
    sntp_request(request,1767225600U,500000,1000000);
    assert(request[0]==0x23 && q9_be_get(request+40,4)==1767225600U+SNTP_EPOCH);
    for(unsigned i=1;i<40;i++) assert(!request[i]);
    assert(q9_be_get(request+44,4)==0x80000000U);
    uint8_t p[49]={0x24,2},sent[8]={1,2,3,4,5,6,7,8};
    for(unsigned i=0;i<8;i++) p[24+i]=sent[i];
    uint32_t now=1767225600,utc=0;
    q9_be_put(p+32,4,now+SNTP_EPOCH);
    q9_be_put(p+40,4,now+SNTP_EPOCH);
    assert(!sntp_decode(p,48,sent,0,30,&utc) && utc==now);
    assert(sntp_decode(p,47,sent,0,0,&utc));
    assert(sntp_decode(p,49,sent,0,0,&utc));
    assert(sntp_decode(p,48,sent,now+301,0,&utc));
    assert(sntp_decode(p,48,sent,now-301,0,&utc));
    assert(sntp_decode(p,48,sent,0,3001,&utc));
    for(unsigned i=0;i<8;i++) {
        p[24+i]^=1;
        assert(sntp_decode(p,48,sent,0,30,&utc));
        p[24+i]^=1;
    }
    for(unsigned i=0;i<256;i++) {
        p[0]=i;
        int valid=(i>>6)!=3 && ((i&63)==0x24 || (i&63)==0x1c);
        assert((sntp_decode(p,48,sent,0,30,&utc)==0)==valid);
    }
    p[0]=0x24;
    for(unsigned i=0;i<256;i++) {
        p[1]=i;
        assert((sntp_decode(p,48,sent,0,30,&utc)==0)==(i>0 && i<=15));
    }
    p[1]=2;
    p[36]=p[44]=127;
    assert(!sntp_decode(p,48,sent,now,30,&utc) && utc==now+1);
    p[36]=128;
    assert(sntp_decode(p,48,sent,now,30,&utc));
    q9_be_put(p+32,4,UINT32_MAX);p[36]=255;
    q9_be_put(p+40,4,0);p[44]=1;
    assert(!sntp_decode(p,48,sent,0,30,&utc) && utc==0U-SNTP_EPOCH);
    p[44]=0;
    assert(sntp_decode(p,48,sent,0,30,&utc));
    puts("PASS SNTP mode, stratum, origin, delay, rounding, clock guard and 2036 rollover");
}
