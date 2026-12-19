#include <assert.h>
#include <stdio.h>
#include "../common/service.c"

static uint8_t pending[512];
static unsigned size,attempt;
static uint32_t clock_ms;
static uint32_t ms(void) { return clock_ms+=20; }
static const uint8_t peer[6]={2,0,0,0,0,2};
static const uint32_t router=0xc0000201,addr=0xc0000202;
static uint32_t via,dest;
static int64_t driver(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    (void)ctx;
    uint8_t *f=(void *)a,*r=pending;
    if(op==Q9D_READ) {
        unsigned len=size;
        assert(len<=n);
        memcpy(f,r,len);
        size=0;
        return len;
    }
    assert(op==Q9D_WRITE && !size);
    memset(r,0,sizeof pending);
    ethernet(r,f+6,peer,rd16(f+12));
    if(rd16(f+12)==0x806) {
        assert(n==60 && rd32(f+38)==via && rd16(f+20)==1);
        memcpy(r+14,f+14,6);
        wr16(r+20,2);memcpy(r+22,peer,6);wr32(r+28,via);
        memcpy(r+32,f+6,6);wr32(r+38,addr);
        size=60;
        return 0;
    }
    assert(n<=494 && n>=60 && !memcmp(f,peer,6) && rd32(f+30)==dest);
    const uint8_t *u=udp_input(f,n,rd16(f+34),9000);
    assert(u && rd16(u+6) && rd16(u)>=1024);
    unsigned len=rd16(u+4);
    ip_header(r+14,20+len,17,dest,addr);
    wr16(r+34,9000);
    wr16(r+36,rd16(u));
    memcpy(r+42,u+8,len-8);
    attempt++;
    if(attempt==1) wr16(r+36,1);
    udp_finish(r+14,r+34,len);
    if(attempt==2) r[40]^=1;
    size=n;
    return 0;
}
int main(void)
{
    struct q9_net_service s={.dev.entry=driver,.mac={2,0,0,0,0,1},.millis=ms};
    q9_net_start(&s);
    s.phase=IDLE;
    s.iface.address=addr;s.iface.gateway=router;s.iface.prefix=24;
    s.lease=UINT32_MAX;
    assert(!q9_udp_bind(&s,1,UINT32_MAX,2222));
    assert(!q9_udp_bind(&s,2,0,2223));
    uint8_t frame[66]={0};
    ethernet(frame,broadcast,peer,0x800);
    for(unsigned i=0;i<6;i++) {
        memset(frame+14,0,20);
        ip_header(frame+14,52,17,i==1?0xc6336401:i==2?addr:router,UINT32_MAX);
        wr16(frame+34,50000);wr16(frame+36,i==3?2223:2222);
        udp_finish(frame+14,frame+34,32);
        if(i==0) frame[40]^=1;
        if(i==4) memcpy(frame,s.mac,6);
        else memcpy(frame,broadcast,6);
        udp_deliver(&s,frame,sizeof frame);
        assert(!!(q9_udp_poll(&s,1)&Q9_SOCK_READABLE)==(i==5));
        assert(!(q9_udp_poll(&s,2)&Q9_SOCK_READABLE));
    }
    q9_udp_close(&s,1);q9_udp_close(&s,2);
    puts("PASS opt-in UDP broadcast, source, checksum and path isolation");
    uint8_t full[42+513]={0};
    s.target=router;s.local_port=49152;s.remote_port=53;
    memcpy(s.peer,peer,6);
    ethernet(full,s.mac,peer,0x800);
    wr16(full+34,53);wr16(full+36,s.local_port);
    for(unsigned n=512;n<=513;n++) {
        memset(full+14,0,20);
        ip_header(full+14,28+n,17,router,addr);
        udp_finish(full+14,full+34,8+n);
        s.reply_limit=Q9_NET_CAP;
        assert(!datagram_reply(&s,full,42+n));
        s.reply_limit=sizeof s.data;
        assert(datagram_reply(&s,full,42+n)==(n==512));
    }
    uint8_t data[453];
    for(unsigned i=0;i<sizeof data;i++) data[i]=(uint8_t)i;
    assert(q9_net_udp_query(&s,router,9000,data,sizeof data)<0);
    assert(q9_net_udp_query(&s,addr,9000,data,1)<0);
    assert(q9_net_udp_query(&s,0xc00002ff,9000,data,1)<0);
    for(unsigned n=0;n<=452;n++) {
        attempt=0;
        via=n&1?router:0xc0000203;
        dest=n&1?0xc6336401:via;
        assert(!q9_net_udp_query(&s,dest,9000,data,n));
        assert(q9_net_ping(&s)<0);
        unsigned steps=0;
        while(s.result==1) { q9_net_step(&s);assert(++steps<200); }
        assert(s.phase==IDLE && !s.result && attempt==3);
        assert(s.length==n && !memcmp(data,s.data,n));
    }
    /* A rejected destination must not allocate a local port. */
    assert(q9_udp_send(&s,1,addr,9000,data,1)==Q9_STREAM_ROUTE);
    assert(!q9_udp_bind(&s,1,addr,12001));
    assert(q9_udp_bind(&s,2,0,12001)==Q9_STREAM_FULL);
    assert(q9_udp_bind(&s,2,0,53)==Q9_STREAM_BAD);
    assert(q9_udp_bind(&s,2,0,49152)==Q9_STREAM_BAD);
    assert(!q9_udp_bind(&s,2,0,0));
    assert(q9_udp_send(&s,1,dest,9000,data,453)==Q9_STREAM_BAD);
    struct q9_udp_packet reply;
    attempt=0;
    for(unsigned n=0;n<5;n++) {
        unsigned count=n==3?452:n==2?0:n;
        assert(q9_udp_poll(&s,1)&Q9_SOCK_WRITABLE);
        assert(q9_udp_send(&s,1,dest,9000,data,count)==(int)count);
        assert(q9_udp_send(&s,2,dest,9000,data,1)==Q9_STREAM_AGAIN);
        assert(!(q9_udp_poll(&s,1)&Q9_SOCK_WRITABLE));
        for(int i=0;i<10;i++) q9_net_step(&s);
        assert(attempt==n+1);
        assert(!!(q9_udp_poll(&s,1)&Q9_SOCK_READABLE)==(n>=2));
        assert(q9_udp_recv(&s,2,&reply)==Q9_STREAM_AGAIN);
    }
    assert(s.stats.drops==1);
    assert(q9_udp_recv(&s,1,&reply)==0 && reply.from==dest && reply.port==9000);
    assert(q9_udp_recv(&s,1,&reply)==452 && !memcmp(reply.bytes,data,452));
    assert(q9_udp_recv(&s,1,&reply)==Q9_STREAM_AGAIN);
    q9_udp_close(&s,1);
    assert(!q9_udp_bind(&s,3,0,12001));
    assert(!q9_udp_bind(&s,4,0,0) && !q9_udp_bind(&s,5,0,0));
    assert(q9_udp_bind(&s,6,0,0)==Q9_STREAM_FULL);
    puts("PASS UDP socket boundaries, single delivery, overflow, port reuse and isolation");
    puts("PASS UDP 0-452 bytes, on-link and routed, bad port and checksum, retries");
}
