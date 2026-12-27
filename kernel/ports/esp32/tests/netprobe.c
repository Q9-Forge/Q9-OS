/* Offline test only. Drive the actual Q9 stack and station queues with
 * synthetic Ethernet frames, without associating or using credentials. */
#include "q9rt.h"
#include "q9help.h"
#include "../../../../driver/network/esp32/station.h"
#define PEER_CHECK(x) do { if(!(x)) return -1; } while(0)
#include "../../../../manager/network/tests/peer_reply.h"

struct probe {
    struct esp_sta sta;
    struct q9_net_service net;
    uint8_t reply[512];
};
_Static_assert(sizeof(struct probe)<=Q9_PROBE_BYTES,"increase probe data size");

static uint32_t clock_ms(void) { return 1000; }

static int respond(struct probe *p)
{
    struct esp_sta *s=&p->sta;
    uint32_t g=sta_load(&s->generation);
    struct esp_sta_frame *frame=sta_peek(&s->tx,g);
    if(!frame) return 0;
    uint8_t *f=frame->bytes,*r=p->reply;
    unsigned n=frame->length;
    if(rd16(f+12)==0x800 && f[23]==6) {
        PEER_CHECK(ipv4(f,n,6)==20 && n>=54);
        unsigned count=rd16(f+16)-20,header=(f[46]>>4)*4;
        PEER_CHECK(header>=20 && header<=count && !transport_sum(f+14,f+34,count));
        unsigned syn=!!(f[47]&TCP_SYN),fin=!!(f[47]&TCP_FIN),len=count-header;
        if(!syn && !len && !fin) { sta_consume(&s->tx);return 0; }
        PEER_CHECK(len<=sizeof p->reply-54);
        memset(r,0,sizeof p->reply);
        ethernet(r,s->mac,peer,0x800);
        ip_header(r+14,40+len,6,server,addr);
        wr16(r+34,rd16(f+36));wr16(r+36,rd16(f+34));
        wr32(r+38,syn?100:rd32(f+42));wr32(r+42,rd32(f+38)+syn+fin+len);
        r[46]=0x50;r[47]=TCP_ACK|(syn?TCP_SYN:(fin?0:TCP_FIN));
        wr16(r+48,1024);
        memcpy(r+54,f+34+header,len);
        wr16(r+50,transport_sum(r+14,r+34,20+len));
        n=54+len;
    } else if(peer_reply(OK,f,n,r)) return -1;
    sta_consume(&s->tx);
    return sta_push(&s->rx,g,r,n);
}
static int complete(struct probe *p)
{
    for(unsigned i=0;i<64;i++) {
        if(respond(p)) return -1;
        q9_net_step(&p->net);
        if(p->net.phase==IDLE) return p->net.result;
    }
    return -1;
}
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    if(fp && q9_help_requested(fp->params,fp->param_size)) {
        q9_putln(1,"Usage: netprobe (offline network test)");
        return 0;
    }
    struct probe *p=state;
    struct q9a_driver_instance dev={&p->sta,q9_esp_station};
    p->sta.mac[0]=2;p->sta.mac[5]=1;
    sta_link(&p->sta,1);
    q9_putln(1,"Offline ESP32 station test (simulated peer)");
    if(q9_net_begin(&p->net,dev,clock_ms) || complete(p) || p->net.iface.address!=addr) return 1;
    q9_putln(1,"DHCP OK");
    if(q9_net_ping(&p->net) || complete(p)) return 2;
    q9_putln(1,"ARP and ICMP OK");
    if(q9_net_tcp_query(&p->net,server,9000,1234,"Q9",2) || complete(p)
       || p->net.length!=2 || memcmp(p->net.data,"Q9",2)) return 3;
    q9_putln(1,"TCP echo OK");
    return 0;
}
