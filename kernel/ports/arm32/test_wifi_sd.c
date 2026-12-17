/* QEMU only. The mock consumes the public test vector and has no network. */
#include "q9driver.h"
#include "q9wifi.h"
#define PEER_CHECK(x) do { if(!(x)) return -1; } while(0)
#include "../../../manager/network/tests/peer.h"
#include "q9crc32.h"
#include "module_format.h"
#include "q9endian.h"
#include "update.h"

__asm__(".pushsection .rodata\nfixture_start: .incbin \"netip.mod\"\nfixture_end: .popsection");
extern const uint8_t fixture_start[],fixture_end[];
static int module_mode;

/* In-memory test peer. It serves a synthetic two-block package. */
/* After the guest stream client exits, two synthetic peers take turns
 * opening the echo server. The listener is started from the shell. */
static unsigned client,tries;
static uint32_t server_seq;
static void incoming(unsigned flags,uint32_t seq,uint32_t ack,unsigned bytes)
{
    uint8_t *p=pending+34;
    memset(pending,0,sizeof pending);
    ethernet(pending,(uint8_t[]){2,0,0,0,0,1},peer,0x800);
    ip_header(pending+14,40+bytes,6,server,addr);
    wr16(p,50000+client);wr16(p+2,19009);
    wr32(p+4,seq);wr32(p+8,ack);p[12]=0x50;p[13]=flags;wr16(p+14,4096);
    for(unsigned i=0;i<bytes;i++) p[20+i]=(uint8_t)(i+client);
    wr16(p+16,transport_sum(pending+14,p,20+bytes));
    size=54+bytes;
}
static int echo_client(const uint8_t *f,unsigned n)
{
    const uint8_t *p=f+34;
    unsigned len=rd16(f+16)-20;
    PEER_CHECK(!size && ipv4(f,n,6)==20 && len>=20 && !transport_sum(f+14,p,len));
    PEER_CHECK(rd16(p+2)==50000+client);
    if(p[13]&TCP_SYN) {
        PEER_CHECK(rd32(p+8)==301);
        server_seq=rd32(p+4)+1;
        incoming(TCP_ACK|TCP_FIN,301,server_seq,389);
    } else if(p[13]&TCP_FIN) {
        PEER_CHECK(rd32(p+4)==server_seq+389);
        incoming(TCP_ACK,691,server_seq+390,0);
        client++;tries=0;
    } else if(len>20) {
        PEER_CHECK(len==409 && rd32(p+4)==server_seq);
        for(unsigned i=0;i<389;i++) PEER_CHECK(p[20+i]==(uint8_t)(i+client));
        incoming(TCP_ACK,691,server_seq+389,0);
    }
    return 0;
}
static int test_server(const uint8_t *f,unsigned n)
{
    static unsigned packages;
    uint8_t *r=pending,*out=r+34;
    const uint8_t *in=f+34;
    unsigned proto=f[23],len=rd16(f+16)-20;
    PEER_CHECK(!size && ipv4(f,n,proto)==20 && rd32(f+30)==server);
    PEER_CHECK(!transport_sum(f+14,in,len));
    memset(r,0,sizeof pending);
    ethernet(r,f+6,peer,0x800);
    wr16(out,rd16(in+2));wr16(out+2,rd16(in));
    if(proto==6) {
        PEER_CHECK(len>=20 && (rd16(in+2)==80 || rd16(in+2)==9000 || rd16(in+2)==9001));
        uint32_t seq=rd32(in+4);
        out[12]=0x50;out[13]=TCP_ACK;wr16(out+14,1024);
        if(in[13]&TCP_SYN) {
            wr32(out+4,30);wr32(out+8,seq+1);out[13]|=TCP_SYN;len=20;
        } else if(rd16(in+2)==80) {
            if((in[13]&TCP_RST) || (len==20 && !(in[13]&TCP_FIN))) return 0;
            wr32(out+4,rd32(in+8));
            wr32(out+8,seq+len-20+(in[13]&TCP_FIN));
            if(!(in[13]&TCP_FIN)) {
                static const char request[]="GET /file HTTP/1.0\r\nHost: peer.test\r\n";
                static const char response[]="HTTP/1.0 200 OK\r\nContent-Length: 5\r\n\r\nA\0B\r\n";
                PEER_CHECK(len>=20+sizeof request-1 && !memcmp(in+20,request,sizeof request-1));
                len=20+sizeof response-1;
                memcpy(out+20,response,sizeof response-1);
                out[13]|=TCP_FIN;
            }
        } else if(rd16(in+2)==9001) {
            if((in[13]&TCP_RST) || (len==20 && !(in[13]&TCP_FIN))) return 0;
            PEER_CHECK(len<=20+Q9_TCP_MSS);
            wr32(out+4,rd32(in+8));
            wr32(out+8,seq+len-20+(in[13]&TCP_FIN));
            if(in[13]&TCP_FIN) client=1;
            out[13]|=in[13]&TCP_FIN;
            memcpy(out+20,in+20,len-20);
        } else if(in[13]&TCP_FIN) {
            wr32(out+4,40);wr32(out+8,seq+1);len=20;
        } else {
            PEER_CHECK(len==28 && !memcmp(in+20,"Q9CHECK1",8));
            wr32(out+4,31);wr32(out+8,seq+8);out[13]|=TCP_FIN;
            memcpy(out+20,"Q9READY1",8);
        }
    } else if(rd16(in+2)==123) {
        PEER_CHECK(len==56 && in[8]==0x23);
        out[8]=0x24;out[9]=2;
        memcpy(out+32,in+48,8);
        wr32(out+40,2208988800U+1767225600U);
        wr32(out+48,2208988800U+1767225600U);
    } else if(rd16(in+2)==53) {
        PEER_CHECK(len>=24 && len<400);
        memcpy(out+8,in+8,len-8);
        wr16(out+10,0x8180);wr16(out+14,1);
        const uint8_t answer[]={192,12,0,1,0,1,0,0,0,30,0,4,192,0,2,1};
        if(len==36 && !memcmp(in+20,"\005alias\004test",12)) {
            /* Deliberately answer this name only once to prove caching. */
            static int asked;
            if(asked++) return 0;
            const uint8_t alias[]={192,12,0,5,0,1,0,0,0,60,0,7,4,'n','e','x','t',192,18};
            memcpy(out+len,alias,sizeof alias);
            len+=sizeof alias;
        } else {
            memcpy(out+len,answer,sizeof answer);
            len+=sizeof answer;
        }
    } else if(len==16) {
        PEER_CHECK(!memcmp(in+8,"Q9CHECK1",8));
        memcpy(out+8,"Q9READY1",8);
    } else {
        PEER_CHECK(len==14);
        unsigned at=rd32(in+8),count=rd16(in+12);
        if(!at) module_mode=count==Q9A_MODULE_HEADER;
        if(module_mode) {
            unsigned total=(uintptr_t)fixture_end-(uintptr_t)fixture_start;
            PEER_CHECK(count<=448 && count<=total && at<=total-count);
            wr32(out+8,at);
            memcpy(out+12,fixture_start+at,count);
            len=count+12;
        } else {
        uint8_t packet[545]="Q9PIUPD1";
        PEER_CHECK(count<=448 && at<=sizeof packet-count);
        q9_putle32(packet,8,1);q9_putle32(packet,16,513);
        q9_putle32(packet,24,Q9_UPDATE_DEST);q9_putle32(packet,28,Q9_UPDATE_DEST);
        q9_putle32(packet,32,Q9_UPDATE_FIRST);
        q9_putle32(packet,20,q9_crc32(packet+32,513));
        if(!at) packages++;
        if(packages==3) packet[sizeof packet-1]^=1;
        wr32(out+8,at);memcpy(out+12,packet+at,count);
        len=count+12;
        }
    }
    ip_header(r+14,20+len,proto,server,addr);
    if(proto==17) wr16(out+4,len);
    unsigned sum=transport_sum(r+14,out,len);
    wr16(out+(proto==17?6:16),sum?sum:65535);
    size=len+34;
    return 0;
}
#include "test_terminal.h"
int64_t synthetic_station(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    extern void Q9X_KPrintf(const char *,...);
    static unsigned drop,down,recovered;
    if(op==Q9D_CONNECTED) return !down;
    if(op==Q9D_NET_MTU) return 480;
    if(op==Q9D_NET_RX_BURST) return 1;
    if(op==Q9D_RECONNECT && down) {
        down=0;recovered=1;
        Q9X_KPrintf("PASS synthetic reassociation\n");
        return 0;
    }
    /* Verify rebind with an actual SYN, independent of console output.
     * Leave this test connection half-open. No real keys or entropy. */
    if(op==Q9D_READ && recovered && !size && !(++recovered%40)) {
        incoming(TCP_SYN,300,0,0);
        uint8_t *p=pending+34;
        wr16(p+2,2222);wr16(p+16,0);
        wr16(p+16,transport_sum(pending+14,p,20));
    }
    if(op==Q9D_READ && drop && !size && !--drop) {
        down=1;
        Q9X_KPrintf("Synthetic link lost\n");
        return -1;
    }
    if(op==Q9D_READ && !size && connection && connection<=3 && next_seq<=301 && !(++attempts%10))
        terminal_frame(TCP_SYN,300,0,0);
    if(op==Q9D_READ && !size && client && client<=2 && !(++tries%20))
        incoming(TCP_SYN,300,0,0);
    if(op==Q9D_WRITE && n>=42) {
        const uint8_t *f=(const void *)a;
        if(n>=54 && rd16(f+12)==0x800 && f[23]==6 && rd16(f+34)==2222) {
            PEER_CHECK((f[47]&(TCP_SYN|TCP_ACK))==(TCP_SYN|TCP_ACK) && rd32(f+42)==301);
            PEER_CHECK(rd16(f+48)==440);
            if(recovered) Q9X_KPrintf("PASS SSH listener SYN ACK after recovery\n");
            recovered=0;
            return 0;
        }
        if(rd16(f+12)==0x800 && f[23]==6 && rd16(f+34)==19010) return terminal_client(f,n);
        if(rd16(f+12)==0x800 && f[23]==6 && rd16(f+34)==19009) return echo_client(f,n);
        if(rd16(f+12)==0x800 && (f[23]==6 || (f[23]==17 && rd16(f+36)!=67)))
            return test_server(f,n);
    }
    if(op==Q9D_READ || op==Q9D_WRITE) return simulated_peer(ctx,op,a,n);
    if(op==Q9D_STATUS && a && n==6) {
        memcpy((void *)a,(uint8_t[]){2,0,0,0,0,1},6);
        return 0;
    }
    if(op==Q9D_STATUS && !a && !n) return 1;
    if(!a || n!=sizeof(struct q9_wifi_join)) return -1;
    struct q9_wifi_join *j=(void *)a;
    if(op==Q9D_STATUS) return j->ssid_len==4 && !memcmp(j->ssid,"IEEE",4);
    if(op!=Q9D_CONTROL) return -1;
    static const uint8_t key[32]={
        0xf4,0x2c,0x6f,0xc5,0x2d,0xf0,0xeb,0xef,0x9e,0xbb,0x4b,0x90,0xb3,0x8a,0x5f,0x90,
        0x2e,0x83,0xfe,0x1b,0x13,0x5a,0x70,0xe2,0x3a,0xed,0x76,0x2e,0x97,0x10,0xa1,0x2e};
    if(j->ssid_len==4 && !memcmp(j->ssid,"DROP",4)) {
        drop=150;
        return 0;
    }
    if(j->binary_pmk && j->key_len==32 && !memcmp(j->key,key,32)) {
        Q9X_KPrintf("PASS synthetic station profile accepted\n");
        return 0;
    }
    Q9X_KPrintf("FAIL synthetic station profile\n");
    return -1;
}
