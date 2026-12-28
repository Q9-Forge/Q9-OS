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
    puts("PASS routed host echo uses gateway MAC and remote IPv4 destination");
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
