#include <assert.h>
#include <stdio.h>
#include "../common/resident.h"
#define PEER_CHECK(x) assert(x)
#include "peer.h"

static uint32_t now;
static uint32_t clock_ms(void) { return now; }
static int up=1;

static int64_t device(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    if(op==Q9D_CONNECTED) return up;
    if(op==Q9D_STATUS) {
        assert(n==6);
        memcpy((void *)a,"abcdef",6);
        return 0;
    }
    if(op==Q9D_NET_MTU || op==Q9D_NET_RX_BURST) return -1;
    return simulated_peer(ctx,op,a,n);
}
static void acquire(struct q9_resident *s)
{
    assert(!q9_resident_begin(s));
    for(int i=0;i<200 && !s->leased;i++) {
        now+=10;
        q9_resident_poll(s,0);
    }
    assert(s->leased);
}
static void ping_once(struct q9_resident *s)
{
    unsigned serial=s->serial;
    int rc=Q9_PING_PENDING;
    for(int i=0;i<200 && rc==Q9_PING_PENDING;i++) {
        now+=10;
        rc=q9_resident_poll(s,1);
    }
    assert(rc==Q9_PING_DONE && s->serial==serial+1 && !s->pending);
}
int main(void)
{
    struct q9_resident s={.link={.dev.entry=device,.millis=clock_ms}};
    assert(q9_resident_poll(&s,1)==Q9_PING_OFFLINE);
    acquire(&s);
    ping_once(&s);
    assert(q9_resident_resolve(&s,"")<0);
    assert(!q9_resident_resolve(&s,"192.0.2.1"));
    assert(q9_resident_resolve(&s,"busy.test")<0);
    assert(q9_resident_poll(&s,0)==Q9_PING_DONE);
    assert(!s.pending && s.job.address==server);
    assert(!q9_resident_resolve(&s,"invalid..test"));
    assert(q9_resident_poll(&s,0)==Q9_PING_TIMEOUT && !s.pending);
    ping_once(&s);
    unsigned count=s.tx;
    for(int i=0;i<2000;i++) {
        now+=1000;
        q9_resident_poll(&s,0);
        assert(s.leased);
    }
    assert(s.tx>count);
    ping_once(&s);
    up=0;
    now+=1100;
    assert(q9_resident_poll(&s,0)==Q9_PING_OFFLINE && !s.leased);
    up=1;
    acquire(&s);
    ping_once(&s);
    puts("PASS resident DNS job handling, DHCP renewal, link recovery and repeated gateway ping");
}
