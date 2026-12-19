#pragma once
/* Same in-memory DHCP/ARP/ICMP peer for native tests and QEMU. */
#include "../common/packet.h"
enum mode {OK,SILENT,XID,MAC,BAD_UDP,BAD_OPTION,NAK,REMOTE,BAD_ECHO,NEW_ADDRESS};
static enum mode mode;
static uint8_t pending[512];
static unsigned size;
static const uint8_t peer[6]={2,1,2,3,4,5};
static const uint32_t server=0xc0000201,addr=0xc0000202;

static int64_t simulated_peer(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    (void)ctx;
    uint8_t *f=(void *)a,*r=pending;
    if(op==Q9D_READ) {
        unsigned len=size;
        PEER_CHECK(len<=n);
        memcpy(f,r,len);
        size=0;
        return len;
    }
    PEER_CHECK(op==Q9D_WRITE && n>=34 && n<=sizeof pending && !size);
    if(mode==SILENT) return 0;
    memset(r,0,sizeof pending);
    ethernet(r,f+6,peer,rd16(f+12));
    size=n;
    if(rd16(f+12)==0x806) {
        PEER_CHECK(n==60 && rd32(f+38)==server && rd16(f+20)==1);
        memcpy(r+14,f+14,6);
        wr16(r+20,2);memcpy(r+22,peer,6);wr32(r+28,server);
        memcpy(r+32,f+6,6);wr32(r+38,addr);
    } else if(f[23]==17) {
        PEER_CHECK(n==342 && ipv4(f,n,17)==20 && rd16(f+34)==68);
        int req=f[284]==3;
        if(rd32(f+54)) {
            PEER_CHECK(req && rd32(f+54)==addr && rd32(f+26)==addr && f[294]==55);
            PEER_CHECK(rd32(f+30)==server || rd32(f+30)==UINT32_MAX);
        } else if(req) PEER_CHECK(rd32(f+296)==addr && rd32(f+302)==server);
        else PEER_CHECK(f[284]==1);
        ip_header(r+14,328,17,server,UINT32_MAX);
        wr16(r+34,67);wr16(r+36,68);wr16(r+38,308);
        uint8_t *d=r+42;
        d[0]=2;d[1]=1;d[2]=6;
        wr32(d+4,rd32(f+46)^(mode==XID));wr32(d+16,mode==NEW_ADDRESS?addr+4:addr);
        memcpy(d+28,f+6,6);d[28]^=mode==MAC;
        wr32(d+236,0x63825363);
        uint8_t opts[]={53,1,req?(mode==NAK?6:5):2,54,4,192,0,2,1,
            1,4,255,255,255,0,3,4,192,0,mode==REMOTE?3:2,1,51,4,0,0,14,16,6,20,
            192,0,2,1,192,0,2,1,0,0,0,0,192,0,2,3,192,0,2,4,255};
        if(mode==BAD_OPTION) opts[1]=255;
        memcpy(d+240,opts,sizeof opts);
        wr16(r+40,checksum(r+34,308,17+308+0xc000+0x201+2*65535)^(mode==BAD_UDP));
    } else {
        PEER_CHECK(n==60 && ipv4(f,n,1)==20 && !checksum(f+34,16,0));
        PEER_CHECK(!memcmp(f,peer,6) && rd32(f+30)==server);
        ip_header(r+14,36,1,server,addr);
        memcpy(r+38,f+38,12);
        r[42]^=mode==BAD_ECHO;
        wr16(r+36,checksum(r+34,16,0));
    }
    return 0;
}
