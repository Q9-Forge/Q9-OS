#include <assert.h>
#include <stdio.h>
#include "../common/dns.h"
#include "../common/packet.h"

int main(void)
{
    struct q9_net_service s={.phase=IDLE,.lease=3600,
        .iface={.address=0xc0000202,.prefix=24,.link_up=1,.id=1}};
    struct q9_dns_query q;
    uint32_t answer=0;
    assert(q9_dns_start(&s,&q,"name.test",42)<0);
    s.dns=0xc0000201;
    assert(q9_dns_start(&s,&q,"bad..test",42)<0);
    assert(q9_dns_start(&s,&q,".test",42)<0);
    assert(q9_dns_start(&s,&q,"-bad.test",42)<0);
    assert(!q9_dns_start(&s,&q,"Name.TEST.",42));
    assert(s.target==s.dns && s.remote_port==53 && s.length==27);
    assert(!memcmp(s.data+12,"\004name\004test\0",11));
    assert(q9_dns_finish(&s,&q,&answer)<0);
    s.phase=IDLE;s.result=0;
    wr16(s.data+2,0x8180);wr16(s.data+6,1);
    uint8_t rr[]={0xc0,12,0,1,0,1,0,0,0,30,0,4,192,0,2,5};
    memcpy(s.data+27,rr,sizeof rr);
    for(unsigned n=0;n<27+sizeof rr;n++) {
        s.length=n;
        assert(q9_dns_finish(&s,&q,&answer)<0 && !answer);
    }
    s.length=27+sizeof rr;
    s.data[13]='N';
    assert(!q9_dns_finish(&s,&q,&answer) && answer==0xc0000205);
    s.data[1]^=1;assert(q9_dns_finish(&s,&q,&answer)<0);s.data[1]^=1;
    s.data[2]|=2;assert(q9_dns_finish(&s,&q,&answer)<0);s.data[2]&=~2;
    s.data[13]='x';assert(q9_dns_finish(&s,&q,&answer)<0);s.data[13]='n';
    for(unsigned i=0;i<256;i++) {
        s.data[28]=i;
        assert((q9_dns_finish(&s,&q,&answer)==0)==(i==12));
    }
    puts("PASS DNS A query, case, compressed response, unrelated ID, bad pointer and truncation");
}
