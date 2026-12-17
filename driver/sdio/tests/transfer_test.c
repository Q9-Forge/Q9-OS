#include "../common/discover.h"
#include <assert.h>
#include <string.h>

struct bus {
    uint32_t irq,arg,size,words[128],index,ms;
    int timeout,fifo;
};
static uint32_t ticks(void *p) { return ((struct bus *)p)->ms++; }
static uint32_t read_reg(void *p,unsigned offset)
{
    struct bus *b=p;
    switch(offset) {
    case 0x24: case 0x10: return 0;
    case 0x30: return b->irq;
    case 0x20: assert(b->index<128);return b->words[b->index++];
    default: assert(0);
    }
}
static void write_reg(void *p,unsigned offset,uint32_t value)
{
    struct bus *b=p;
    switch(offset) {
    case 0x30: b->irq&=~value;break;
    case 4: b->size=value;break;
    case 8: b->arg=value;break;
    case 12: {
        unsigned write=b->arg>>31;
        assert(value==(write?0x353a0000:0x353a0010));
        assert((b->arg&0x7ffffe00)==(b->fifo?0x21000000:0x15fc0000));
        unsigned n=b->arg&511;
        assert(b->size==0x10000+(n?n:512));
        b->irq=b->timeout?1:3|(write?16:32);
        b->index=0;
        break;
    }
    case 0x20: assert(b->index<128);b->words[b->index++]=value;break;
    default: assert(0);
    }
}
int main(void)
{
    struct bus b={0};
    struct q9_sd s={.io={&b,read_reg,write_reg,ticks}};
    uint8_t src[513],dst[513]={0};
    for(unsigned i=0;i<sizeof src;i++) src[i]=(uint8_t)i;
    for(unsigned n=4;n<=512;n+=4) {
        assert(!q9_sdio_write(&s,1,0xfe00,src+1,n));
        assert(b.index==n/4 && b.words[0]==0x04030201);
        assert(!q9_sdio_read(&s,1,0xfe00,dst+1,n));
        assert(b.index==n/4 && !memcmp(src+1,dst+1,n));
    }
    assert(q9_sdio_write(&s,1,0xfe00,src,0)==Q9_SD_RANGE);
    assert(q9_sdio_write(&s,1,0xfe00,src,516)==Q9_SD_RANGE);
    assert(q9_sdio_read(&s,1,0x1fffc,dst,8)==Q9_SD_RANGE);
    assert(q9_sdio_read(&s,1,0xfe00,dst,3)==Q9_SD_RANGE);
    b.fifo=1;
    assert(!q9_sdio_fifo_write(&s,2,0x8000,src,64));
    assert(!q9_sdio_fifo_read(&s,2,0x8000,dst,64));
    assert(!memcmp(src,dst,64));
    b.fifo=0;
    b.timeout=1;
    assert(q9_sdio_write(&s,1,0xfe00,src,4)==Q9_SD_TIMEOUT && !b.index);
}
