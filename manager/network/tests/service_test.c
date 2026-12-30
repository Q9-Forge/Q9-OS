#include <assert.h>
#include <stdio.h>
#include "../common/service.c"
#include "../common/recovery.h"

#define PEER_CHECK(x) assert(x)
#include "peer.h"
static uint32_t clock_ms;
static uint32_t ms(void) { return clock_ms+=10; }
static int exchange(struct q9_net_service *s)
{
    q9_net_start(s);
    while(s->phase==DISCOVER || s->phase==REQUEST) q9_net_step(s);
    if(s->phase==OFFLINE) return s->result;
    int rc=q9_net_ping(s);
    if(rc) return rc;
    while(s->result==1) q9_net_step(s);
    return s->result;
}
static unsigned joins,leases,broadcast_loss,unicast_retries;
static unsigned bad_read,bad_write,connected=1;
static int64_t flaky(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    if(op==Q9D_RECONNECT) {
        if(++joins==1) return -1;
        connected=1;
        return 0;
    }
    if(op==Q9D_CONNECTED) return connected;
    if(op==Q9D_READ && bad_read) { bad_read--;return -1; }
    if(op==Q9D_WRITE && bad_write) { bad_write--;return -1; }
    if(broadcast_loss && op==Q9D_WRITE && n==342 && rd16((uint8_t *)a+34)==68) {
        if(((uint8_t *)a)[52]&128) return 0;
        unicast_retries++;
    }
    return simulated_peer(ctx,op,a,n);
}
static int acquire(void *ctx,unsigned abi,struct q9_net_link *link,struct q9_net_job *job)
{
    assert(connected && abi==Q9_NET_ABI && !job);
    assert(!link->lease && !link->address && !link->prefix);
    if(++leases==1) return -1;
    struct q9_net_service *s=ctx;
    if(exchange(s)) return -1;
    link->lease=s->lease;
    return 0;
}
static void losses(void)
{
    struct q9_net_service s={.dev.entry=flaky,.mac={2,0,0,0,0,1},.millis=ms};
    assert(!exchange(&s));
    bad_read=bad_write=1;
    assert(!q9_net_ping(&s));
    for(unsigned i=0;i<400 && s.result==1;i++) q9_net_step(&s);
    assert(!s.result && s.lease && !s.read_errors && !s.write_errors);
    assert(s.stats.drops==2 && s.stats.rx==s.rx && s.stats.tx==s.tx);
    bad_read=4;
    for(int i=0;i<4;i++) q9_net_step(&s);
    assert(s.phase==OFFLINE && !s.lease);
    assert(!exchange(&s));
    connected=0;bad_read=1;q9_net_step(&s);
    assert(s.phase==OFFLINE);
    struct q9_net_link link={.dev=s.dev,.lease=1,.address=1,.prefix=1};
    s.streams[0].handle=21;
    s.generation=5;
    assert(q9_net_recover(&link,acquire,&s)<0 && !leases);
    assert(q9_net_recover(&link,acquire,&s)<0 && joins==2 && leases==1);
    assert(!q9_net_recover(&link,acquire,&s) && joins==2 && leases==2);
    assert(link.lease==3600 && !s.streams[0].handle && s.generation==5);
    assert(s.stats.recoveries==2);
    s.stats.monitor_link=1;
    clock_ms+=1000;
    q9_net_step(&s);
    assert(s.stats.rx_rate && s.stats.tx_rate);
    connected=0;clock_ms+=1000;
    q9_net_step(&s);
    assert(s.phase==OFFLINE && !s.stats.rx_rate && !s.stats.tx_rate);
    assert(!q9_net_recover(&link,acquire,&s) && s.stats.recoveries==3);
    mode=NEW_ADDRESS;clock_ms+=1800000;
    q9_net_step(&s);
    assert(s.phase==OFFLINE && !s.iface.address);
    mode=OK;
    assert(!q9_net_recover(&link,acquire,&s) && s.stats.recoveries==4);
    puts("PASS idle link loss, changed DHCP address, traffic rates and recovery totals");
    unsigned delay=1;
    for(unsigned i=0;i<12;i++) {
        assert(delay==(i<5?(1U<<i):30));
        delay=q9_net_backoff(delay);
    }
    puts("PASS reassociation, failed DHCP retry, stale stream cleanup and gateway reply");
    puts("PASS transient frame loss, repeated failure and disconnected link");
}
/* Off-subnet ICMP must use the gateway MAC but the remote IP. */
static const uint32_t destination=0xcb007109U;
static int64_t routed(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    const uint8_t *f=(const void *)a;
    if(op!=Q9D_WRITE || n!=60 || rd16(f+12)!=0x800 || f[23]!=1)
        return simulated_peer(ctx,op,a,n);
    assert(!size && !memcmp(f,peer,6) && rd32(f+30)==destination);
    assert(ipv4(f,n,1)==20 && !checksum(f+34,16,0));
    memset(pending,0,60);
    ethernet(pending,f+6,peer,0x800);
    ip_header(pending+14,36,1,destination,addr);
    memcpy(pending+38,f+38,12);
    wr16(pending+36,checksum(pending+34,16,0));
    size=60;
    return 0;
}
static void routed_echo(void)
{
    struct q9_net_service s={.dev.entry=simulated_peer,.mac={2,0,0,0,0,1},.millis=ms};
    assert(!exchange(&s));
    s.dev.entry=routed;
    assert(q9_net_echo(&s,s.iface.address)<0);
    assert(q9_net_echo(&s,UINT32_MAX)<0);
    assert(!q9_net_echo(&s,destination) && s.next_hop==server);
    q9_net_step(&s);q9_net_step(&s);
    assert(s.phase==IDLE && !s.result);
    assert(s.hops==64);
    puts("PASS routed host echo uses gateway MAC and remote IPv4 destination");
}
static unsigned echoes,lost;
static int64_t lossy(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    const uint8_t *f=(const void *)a;
    if(op==Q9D_WRITE && rd16(f+12)==0x800 && f[23]==1) {
        echoes++;
        if(lost) { lost--;return 0; }
    }
    return routed(ctx,op,a,n);
}
/* A caller that counts losses must see every one of them. */
static void single_echo(void)
{
    struct q9_net_service s={.dev.entry=simulated_peer,.mac={2,0,0,0,0,1},.millis=ms};
    assert(!exchange(&s));
    s.dev.entry=lossy;
    for(unsigned once=0;once<2;once++) {
        echoes=0;lost=1;
        assert(!q9_net_echo(&s,destination));
        s.once=once;
        while(s.result==1) q9_net_step(&s);
        assert(once?s.result==-4 && echoes==1:!s.result && echoes==2);
    }
    /* The next request and the next lease have their retries back. */
    echoes=0;lost=2;
    assert(!q9_net_echo(&s,destination) && !s.once);
    while(s.result==1) q9_net_step(&s);
    assert(!s.result && echoes==3);
    puts("PASS single echo without a hidden retry");
}
static int64_t trial_peer(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    if(op==Q9D_NET_MTU) return 480;
    if(op==Q9D_NET_RX_BURST || op==Q9D_CONNECTED) return 1;
    if(op==Q9D_STATUS && n==6) {
        memcpy((void *)a,(uint8_t[]){2,0,0,0,0,1},6);
        return 0;
    }
    return simulated_peer(ctx,op,a,n);
}
static void trial(void)
{
    struct q9_net_service s={0};
    struct q9a_driver_instance dev={.entry=trial_peer};
    assert(!q9_net_configure(&s,dev,ms));
    assert(s.lease && s.mtu==480 && s.rx_burst==1 && s.stats.monitor_link);
    assert(!q9_net_ping(&s));
    while(s.phase==RESOLVE || s.phase==ECHO) q9_net_step(&s);
    assert(s.phase==IDLE && !s.result && s.rtt);
}
/* A station behind an access point that drops broadcasts, or some of them. */
static uint8_t station[6]={2,9,9,9,9,1};
static const uint32_t station_address=0xc0000209U;
static unsigned broadcasts,directs,deaf;
static int64_t wireless(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    const uint8_t *f=(const void *)a;
    if(op!=Q9D_WRITE) return simulated_peer(ctx,op,a,n);
    int lookup=rd16(f+12)==0x806;
    if(lookup && rd16(f+20)==ARP_REQUEST && rd32(f+38)==station_address) {
        if(f[0]&1) { broadcasts++;if(deaf) { deaf--;return 0; } }
        else { directs++;if(memcmp(f,station,6)) return 0; }
        assert(!size);
        memset(pending,0,60);
        ethernet(pending,f+6,station,0x806);
        memcpy(pending+14,f+14,6);
        wr16(pending+20,ARP_REPLY);memcpy(pending+22,station,6);wr32(pending+28,station_address);
        memcpy(pending+32,f+6,6);wr32(pending+38,addr);
        size=60;
        return 0;
    }
    if(!lookup && f[23]==1 && rd32(f+30)==station_address) {
        assert(!size && !memcmp(f,station,6));
        memset(pending,0,60);
        ethernet(pending,f+6,station,0x800);
        ip_header(pending+14,36,1,station_address,addr);
        memcpy(pending+38,f+38,12);
        wr16(pending+36,checksum(pending+34,16,0));
        size=60;
        return 0;
    }
    if(lookup && rd16(f+20)==ARP_REPLY) return 0;
    return simulated_peer(ctx,op,a,n);
}
static void announce(struct q9_net_service *s,uint32_t from,const uint8_t *mac)
{
    memset(pending,0,60);
    ethernet(pending,broadcast,mac,0x806);
    wr16(pending+14,1);wr16(pending+16,0x800);pending[18]=6;pending[19]=4;
    wr16(pending+20,ARP_REQUEST);memcpy(pending+22,mac,6);wr32(pending+28,from);
    wr32(pending+38,addr);
    size=60;
    q9_net_step(s);
    assert(!size);
}
static int reach(struct q9_net_service *s)
{
    broadcasts=directs=0;
    assert(!q9_net_echo(s,station_address));
    while(s->result==1) q9_net_step(s);
    return s->result;
}
static void neighbors(void)
{
    struct q9_net_service s={.dev.entry=wireless,.mac={2,0,0,0,0,1},.millis=ms};
    assert(!exchange(&s));
    /* Five lost broadcasts are survivable, six are not. */
    deaf=5;assert(!reach(&s) && broadcasts==6 && !directs);
    q9_net_start(&s);
    while(s.phase!=IDLE) q9_net_step(&s);
    deaf=6;
    uint32_t begin=clock_ms;
    assert(reach(&s)==-4 && broadcasts==6 && s.phase==IDLE && s.lease);
    assert(clock_ms-begin>=ARP_TRIES*ARP_WAIT && clock_ms-begin<ARP_TRIES*ARP_WAIT+500);
    /* The station introduces itself, then no broadcast ever gets through. */
    announce(&s,station_address,station);
    deaf=1000;
    for(unsigned i=0;i<100;i++) assert(!reach(&s) && directs==1 && !broadcasts);
    /* A new hardware address is found by the broadcast in between. */
    deaf=0;station[5]=2;
    assert(!reach(&s) && directs==1 && broadcasts==1);
    deaf=1000;
    assert(!reach(&s) && directs==1 && !broadcasts);
    /* A busy network replaces the entry unheard for longest, never this one. */
    for(unsigned i=0;i<3*Q9_ARP_SLOTS;i++) {
        uint8_t mac[6]={2,7,7,7,7,(uint8_t)i};
        clock_ms+=1000;
        announce(&s,0xc0000220U+i,mac);
        assert(!reach(&s) && directs==1 && !broadcasts);
    }
    /* Foreign subnets are never remembered. */
    uint8_t foreign[6]={2,8,8,8,8,8};
    announce(&s,0xcb007109U,foreign);
    assert(!neighbor(&s,0xcb007109U));
    deaf=0;station[5]=1;
    puts("PASS direct lookup of known stations, lost broadcasts, changed address and eviction");
}
/* Pings from outside. The answer replaces the request in the test queue. */
static uint8_t answer[1536];
static unsigned answered;
static const uint8_t *request;
static unsigned request_size;
static int64_t pinging(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    if(op==Q9D_READ && request) {
        assert(request_size<=n);
        memcpy((void *)a,request,request_size);
        request=NULL;
        return request_size;
    }
    if(op==Q9D_WRITE && rd16((uint8_t *)a+12)==0x800 && ((uint8_t *)a)[23]==1 && !((uint8_t *)a)[34]) {
        assert(n<=sizeof answer);
        memcpy(answer,(void *)a,n);
        answered=n;
        return 0;
    }
    return simulated_peer(ctx,op,a,n);
}
static unsigned knock(struct q9_net_service *s,const uint8_t *f,unsigned n)
{
    answered=0;request=f;request_size=n;
    q9_net_step(s);
    assert(!request && s->phase==IDLE && s->lease);
    return answered;
}
/* A request as a LAN host sends it, optionally with IP options. */
static unsigned knocking(uint8_t *f,const struct q9_net_service *s,unsigned payload,unsigned options)
{
    unsigned h=20+options,len=payload+8;
    memset(f,0,1536);
    ethernet(f,s->mac,peer,0x800);
    ip_header(f+14,h+len,1,server,s->iface.address);
    f[14]=0x40|h/4;
    memset(f+34,1,options);
    wr16(f+24,0);wr16(f+24,checksum(f+14,h,0));
    uint8_t *p=f+14+h;
    p[0]=8;wr16(p+4,0x1234);wr16(p+6,7);
    for(unsigned i=0;i<payload;i++) p[8+i]=i*11+3;
    wr16(p+2,checksum(p,len,0));
    return 14+h+len<60?60:14+h+len;
}
static void answers(void)
{
    struct q9_net_service s={.dev.entry=pinging,.mac={2,0,0,0,0,1},.millis=ms};
    uint8_t f[1536];
    assert(!exchange(&s));
    s.mtu=1500;
    static const unsigned payloads[]={0,1,17,18,19,56,57,1471,1472};
    for(unsigned i=0;i<sizeof payloads/sizeof *payloads;i++) {
        unsigned len=payloads[i],n=knocking(f,&s,len,0);
        memset(answer,255,sizeof answer);
        assert(knock(&s,f,n)==(42+len<60?60:42+len));
        assert(!memcmp(answer,peer,6) && !memcmp(answer+6,s.mac,6));
        assert(ipv4(answer,answered,1)==20 && rd16(answer+16)==28+len);
        assert(rd32(answer+26)==s.iface.address && rd32(answer+30)==server);
        assert(!rd16(answer+34) && !checksum(answer+34,8+len,0));
        assert(!memcmp(answer+38,f+38,4+len));
        for(unsigned j=42+len;j<answered;j++) assert(!answer[j]);
    }
    /* Everything that is not an intact ping to this station stays unanswered. */
    unsigned n=knocking(f,&s,56,0);
    f[50]^=1;assert(!knock(&s,f,n));
    n=knocking(f,&s,56,0);f[34]=13;assert(!knock(&s,f,n));
    n=knocking(f,&s,56,0);memset(f,255,6);assert(!knock(&s,f,n));
    n=knocking(f,&s,56,0);wr32(f+30,addr|255);wr16(f+24,0);wr16(f+24,checksum(f+14,20,0));assert(!knock(&s,f,n));
    n=knocking(f,&s,56,0);wr32(f+26,UINT32_MAX);wr16(f+24,0);wr16(f+24,checksum(f+14,20,0));assert(!knock(&s,f,n));
    n=knocking(f,&s,56,0);wr32(f+26,addr);wr16(f+24,0);wr16(f+24,checksum(f+14,20,0));assert(!knock(&s,f,n));
    n=knocking(f,&s,56,0);wr16(f+20,0x2000);wr16(f+24,0);wr16(f+24,checksum(f+14,20,0));assert(!knock(&s,f,n));
    n=knocking(f,&s,56,0);assert(!knock(&s,f,n-1));
    n=knocking(f,&s,56,4);assert(!knock(&s,f,n));
    s.mtu=0;
    n=knocking(f,&s,452,0);assert(knock(&s,f,n)==494);
    n=knocking(f,&s,453,0);assert(!knock(&s,f,n));
    /* Our own ping is not disturbed by one from outside. */
    n=knocking(f,&s,56,0);
    assert(!q9_net_ping(&s));
    q9_net_step(&s);answered=0;request=f;request_size=n;
    while(s.result==1) q9_net_step(&s);
    assert(!s.result && answered==98);
    puts("PASS answers to pings, without broadcasts, fragments and damaged frames");
}
int main(void)
{
    struct q9_net_service retry={.dev.entry=flaky,.mac={2,0,0,0,0,1},.millis=ms};
    mode=OK;
    broadcast_loss=1;
    assert(!exchange(&retry) && unicast_retries==2);
    broadcast_loss=0;
    puts("PASS lost broadcast offer and ACK recovered by unicast");
    trial();
    struct q9_net_service s={.dev.entry=simulated_peer,.mac={2,0,0,0,0,1},.millis=ms};
    losses();
    routed_echo();
    single_echo();
    neighbors();
    answers();
    clock_ms=UINT32_MAX-25;
    assert(!exchange(&s) && s.lease==3600 && s.tx==4 && s.rx==4 && s.rtt);
    assert(s.phase==IDLE && s.sequence==1 && s.dns[0]==server);
    assert(s.dns[1]==0xc0000203 && s.dns[2]==0xc0000204);
    s.cache[0].lifetime=3600000;s.cache[0].started=clock_ms;
    for(int i=0;i<100;i++) q9_net_step(&s);
    assert(s.tx==4 && !q9_net_ping(&s) && q9_net_ping(&s)<0);
    q9_net_step(&s);q9_net_step(&s);
    assert(s.phase==IDLE && s.tx==6 && s.sequence==2 && !s.result);
    clock_ms+=1800000;
    q9_net_step(&s);
    assert(s.tx==7 && !s.age && !s.renewing && s.lease==3600);
    assert(s.cache[0].lifetime);
    s.cache[0].started=clock_ms;
    s.dns[1]=0xc0000205;
    clock_ms+=1800000;q9_net_step(&s);
    assert(!s.cache[0].lifetime && s.dns[1]==0xc0000203);
    mode=SILENT;
    clock_ms+=1800000;q9_net_step(&s);
    assert(s.renewing==2);
    clock_ms+=1350000;q9_net_step(&s);
    assert(s.renewing==3);
    clock_ms+=450000;q9_net_step(&s);
    assert(s.phase==OFFLINE && !s.lease && q9_net_ping(&s)<0);
    mode=OK;
    assert(!exchange(&s));
    mode=SILENT;
    clock_ms+=1800000;q9_net_step(&s);
    mode=OK;
    clock_ms+=1350000;q9_net_step(&s);
    assert(s.phase==IDLE && !s.age && !s.renewing && s.lease==3600);
    mode=NAK;
    clock_ms+=1800000;q9_net_step(&s);
    assert(s.phase==OFFLINE && !s.lease && s.result==-2);
    for(mode=SILENT;mode<=BAD_OPTION;mode++) assert(exchange(&s)==-4 && s.tx==3);
    mode=NAK;assert(exchange(&s)==-2);
    mode=REMOTE;assert(exchange(&s)==-3 && s.tx==2);
    mode=BAD_ECHO;assert(exchange(&s)==-4 && s.tx==6);
    assert(s.phase==IDLE && s.lease);
    mode=OK;
    assert(!q9_net_ping(&s));
    q9_net_step(&s);q9_net_step(&s);
    assert(!s.result && s.phase==IDLE);
    uint32_t renewals=s.xid;
    s.sequence=65530;
    for(unsigned i=0;i<90*48;i++) {
        clock_ms+=1800000;
        q9_net_step(&s);
        assert(!s.renewing && s.lease==3600 && s.phase==IDLE);
        assert(!q9_net_ping(&s));
        q9_net_step(&s);q9_net_step(&s);
        assert(s.phase==IDLE && !s.result);
    }
    assert(s.xid-renewals==90*48);
    puts("PASS 90 simulated days, 4320 renewals and pings across timer and ICMP wrap");
    puts("PASS repeated gateway ping, timeout recovery, DHCP renewal, rebind and expiry");
}
