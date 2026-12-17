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
static unsigned joins,leases;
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
    unsigned delay=1;
    for(unsigned i=0;i<12;i++) {
        assert(delay==(i<5?(1U<<i):30));
        delay=q9_net_backoff(delay);
    }
    puts("PASS reassociation, failed DHCP retry, stale stream cleanup and gateway reply");
    puts("PASS transient frame loss, repeated failure and disconnected link");
}
int main(void)
{
    struct q9_net_service s={.dev.entry=simulated_peer,.mac={2,0,0,0,0,1},.millis=ms};
    losses();
    clock_ms=UINT32_MAX-25;
    assert(!exchange(&s) && s.lease==3600 && s.tx==4 && s.rx==4 && s.rtt);
    assert(s.phase==IDLE && s.sequence==1 && s.dns==server);
    for(int i=0;i<100;i++) q9_net_step(&s);
    assert(s.tx==4 && !q9_net_ping(&s) && q9_net_ping(&s)<0);
    q9_net_step(&s);q9_net_step(&s);
    assert(s.phase==IDLE && s.tx==6 && s.sequence==2 && !s.result);
    clock_ms+=1800000;
    q9_net_step(&s);
    assert(s.tx==7 && !s.age && !s.renewing && s.lease==3600);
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
