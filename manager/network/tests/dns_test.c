#include <assert.h>
#include <stdio.h>
#include "../common/dns.h"
#include "../common/packet.h"

static uint32_t now;
static uint32_t millis(void) { return now; }
static const uint8_t cname[]={192,12,0,5,0,1,0,0,0,2,0,7,4,'n','e','x','t',192,17};
static const uint8_t next_a[]={4,'N','e','X','t',192,17,0,1,0,1,0,0,0,60,0,4,192,0,2,8};
static void response(struct q9_net_service *s,unsigned count)
{
    s->phase=IDLE;s->result=0;
    wr16(s->data+2,0x8180);wr16(s->data+6,count);
}
static void record(struct q9_net_service *s,const uint8_t *rr,unsigned n)
{
    assert(s->length+n<=sizeof s->data);
    memcpy(s->data+s->length,rr,n);
    s->length+=n;
}
static void bounds(void)
{
    struct q9_net_service s={.phase=IDLE,.lease=3600,.millis=millis,
        .dns={0xc0000201},.iface={.address=0xc0000202,.prefix=24,.link_up=1,.id=1}};
    struct q9_dns_query q;
    uint32_t ip=0;
    char name[]="name.test";
    uint8_t answer[]={192,12,0,1,0,1,0,1,0,0,0,4,192,0,2,1};
    for(unsigned i=0;i<=Q9_DNS_CACHE;i++) {
        name[0]='a'+i;
        assert(!q9_dns_start(&s,&q,name,i) && !q.cached);
        response(&s,1);
        record(&s,answer,sizeof answer);
        assert(!q9_dns_finish(&s,&q,&ip));
    }
    assert(s.cache[0].lifetime==3600000);
    assert(!q9_dns_start(&s,&q,"bame.test",10) && q.cached);
    assert(!q9_dns_finish(&s,&q,&ip));
    assert(!q9_dns_start(&s,&q,"aame.test",11) && !q.cached);
    for(unsigned i=0;i<=Q9_DNS_ALIASES;i++) {
        response(&s,1);
        record(&s,cname,sizeof cname);
        s.data[27+13]='b'+i;
        int rc=q9_dns_finish(&s,&q,&ip);
        assert(i<Q9_DNS_ALIASES?rc==1:rc<0);
    }
    puts("PASS DNS cache eviction, lifetime cap and bounded alias depth");
}
static void aliases(void)
{
    struct q9_net_service s={.phase=IDLE,.lease=3600,.millis=millis,
        .dns={0xc0000201},.iface={.address=0xc0000202,.prefix=24,.link_up=1,.id=1}};
    struct q9_dns_query q;
    uint32_t ip=0;
    now=UINT32_MAX-1000;
    assert(!q9_dns_start(&s,&q,"name.test",1));
    response(&s,2);
    record(&s,next_a,sizeof next_a);
    record(&s,cname,sizeof cname);
    assert(!q9_dns_finish(&s,&q,&ip) && ip==0xc0000208);
    now+=1999;
    assert(!q9_dns_start(&s,&q,"NAME.test.",2) && s.phase==IDLE && q.cached==ip);
    assert(!q9_dns_finish(&s,&q,&ip));
    now++;
    assert(!q9_dns_start(&s,&q,"name.test",3) && s.phase==RESOLVE);
    response(&s,1);
    record(&s,cname,sizeof cname);
    assert(q9_dns_finish(&s,&q,&ip)==1 && s.phase==RESOLVE && q.id==4);
    assert(!memcmp(s.data+12,"\004next\004test",11));
    response(&s,1);
    record(&s,next_a,sizeof next_a);
    s.data[27+14]=0; /* zero TTL */
    assert(!q9_dns_finish(&s,&q,&ip) && ip==0xc0000208);
    assert(!q9_dns_start(&s,&q,"name.test",5) && !q.cached);
    response(&s,1);
    record(&s,cname,sizeof cname);
    assert(q9_dns_finish(&s,&q,&ip)==1);
    response(&s,1);
    record(&s,cname,sizeof cname);
    memcpy(s.data+27+13,"name",4);
    assert(q9_dns_finish(&s,&q,&ip)<0);
    assert(!q9_dns_start(&s,&q,"name.test",6));
    response(&s,1);
    record(&s,cname,sizeof cname);
    s.data[27+11]=6;
    assert(q9_dns_finish(&s,&q,&ip)<0);
    puts("PASS DNS compressed CNAME, answer order, TTL wrap, zero TTL, follow-up and loop rejection");
    s.dns[1]=0xc0000203;s.dns[2]=0xc0000204;
    assert(!q9_dns_start(&s,&q,"next.test",7));
    unsigned port=q.port;
    s.phase=IDLE;s.result=-4;
    assert(q9_dns_finish(&s,&q,&ip)==1 && s.target==s.dns[1] && q.port!=port);
    response(&s,0);s.data[3]=0x82;
    assert(q9_dns_finish(&s,&q,&ip)==1 && s.target==s.dns[2]);
    response(&s,1);
    record(&s,next_a,sizeof next_a);
    assert(!q9_dns_finish(&s,&q,&ip) && ip==0xc0000208);
    assert(!q9_dns_start(&s,&q,"none.test",10));
    response(&s,0);s.data[3]=0x83;
    assert(q9_dns_finish(&s,&q,&ip)<0 && s.phase==IDLE && !q.server);
    puts("PASS DNS timeout, SERVFAIL, third server and terminal NXDOMAIN");
}

int main(void)
{
    struct q9_net_service s={.phase=IDLE,.lease=3600,.millis=millis,
        .iface={.address=0xc0000202,.prefix=24,.link_up=1,.id=1}};
    struct q9_dns_query q;
    uint32_t answer=0;
    assert(q9_dns_start(&s,&q,"name.test",42)<0);
    s.dns[0]=0xc0000201;
    assert(q9_dns_start(&s,&q,"bad..test",42)<0);
    assert(q9_dns_start(&s,&q,".test",42)<0);
    assert(q9_dns_start(&s,&q,"-bad.test",42)<0);
    assert(!q9_dns_start(&s,&q,"Name.TEST.",42));
    assert(s.target==s.dns[0] && s.remote_port==53 && s.length==27);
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
    bounds();
    aliases();
    puts("PASS DNS A query, case, compressed response, unrelated ID, bad pointer and truncation");
}
