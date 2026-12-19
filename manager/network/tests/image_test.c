/* Offline staging exercise only. No socket, boot, filesystem write or jump.
 * The simulated peer serves byte ranges of an ordinary Zero RAM package.
 * CRC detects corruption, not sender identity. */
#include <assert.h>
#include <stdio.h>
#include "../common/service.c"
#include "../../../kernel/ports/arm32/update.h"
#include "../../../driver/system/bcm/ram_update.h"

enum fault { VALID, LOST, WRONG_OFFSET, BAD_IMAGE, SHORT, SILENT };
static enum fault fault;
static uint8_t packet[Q9_UPDATE_HEADER+Q9_UPDATE_LIMIT],stage[Q9_UPDATE_LIMIT];
static uint8_t reply[512];
static unsigned total,pending,dropped;
static uint32_t now;
static uint32_t ms(void) { return now+=10; }
static const uint32_t addr=0xc0000202,server=0xc0000203;
static const uint8_t peer[6]={2,0,0,0,0,3};

static int64_t driver(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    (void)ctx;
    uint8_t *f=(void *)a,*r=reply;
    if(op==Q9D_READ) {
        unsigned len=pending;
        assert(len<=n);
        memcpy(f,r,len);
        pending=0;
        return len;
    }
    assert(op==Q9D_WRITE && !pending);
    memset(r,0,sizeof reply);
    ethernet(r,f+6,peer,rd16(f+12));
    if(rd16(f+12)==0x806) {
        assert(rd32(f+38)==server);
        memcpy(r+14,f+14,6);
        wr16(r+20,2);memcpy(r+22,peer,6);wr32(r+28,server);
        memcpy(r+32,f+6,6);wr32(r+38,addr);
        pending=60;
        return 0;
    }
    const uint8_t *u=udp_input(f,n,rd16(f+34),9000);
    assert(u && rd16(u+4)==14);
    uint32_t at=rd32(u+8),len=rd16(u+12);
    assert(at<total && len<=total-at && len<=448);
    if(fault==SILENT || (fault==LOST && at && !dropped++)) return 0;
    if(fault==SHORT) len--;
    ip_header(r+14,32+len,17,server,addr);
    wr16(r+34,9000);wr16(r+36,rd16(u));
    wr32(r+42,fault==WRONG_OFFSET && at?0:at);
    memcpy(r+46,packet+at,len);
    if(fault==BAD_IMAGE && at+len==total) r[45+len]^=1;
    udp_finish(r+14,r+34,len+12);
    pending=46+len;
    if(pending<60) pending=60;
    return 0;
}

static int fetch(struct q9_net_service *s,uint32_t at,uint8_t *out,unsigned n)
{
    uint8_t req[6];
    wr32(req,at);wr16(req+4,n);
    if(q9_net_udp_query(s,server,9000,req,sizeof req)) return 0;
    for(unsigned i=0;i<500 && s->result==1;i++) q9_net_step(s);
    if(s->result || s->length!=n+4 || rd32(s->data)!=at) return 0;
    memcpy(out,s->data+4,n);
    return 1;
}
static int simulate(void)
{
    struct q9_net_service s={.dev.entry=driver,.mac={2,0,0,0,0,1},.millis=ms};
    q9_net_start(&s);
    s.phase=IDLE;s.lease=UINT32_MAX;
    s.iface.address=addr;s.iface.prefix=24;
    uint8_t header[Q9_UPDATE_HEADER];
    uint32_t size,crc;
    if(!fetch(&s,0,header,sizeof header) || !q9_update_header(header,&size,&crc)) return 0;
    if(size!=total-sizeof header) return 0;
    for(unsigned at=0;at<size;) {
        unsigned len=size-at>448?448:size-at;
        if(!fetch(&s,at+sizeof header,stage+at,len)) return 0;
        at+=len;
    }
    return q9_update_image(stage,size,crc);
}
int main(void)
{
    total=fread(packet,1,sizeof packet,stdin);
    assert(total>Q9_UPDATE_HEADER && getchar()==EOF);
    for(fault=VALID;fault<=SILENT;fault++) {
        memset(stage,0,sizeof stage);
        int ok=simulate();
        assert(ok==(fault==VALID || fault==LOST));
        if(ok) assert(!memcmp(stage,packet+Q9_UPDATE_HEADER,total-Q9_UPDATE_HEADER));
    }
    assert(dropped);
    printf("PASS %u byte package, simulated UDP, lost block recovery, wrong offset, corrupt, short and silent peer rejection\n",total);
}
