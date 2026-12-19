#include "../common/sdhost.h"
#include <assert.h>
struct model {
    uint32_t regs[24],ms,word,syncs,commands;
    int stuck,crc,stall,busy;
};
static uint32_t ticks(void *p) { return ((struct model *)p)->ms++; }
static uint32_t reg(void *p,unsigned off)
{
    struct model *m=p;
    if(off==0x34 && (m->regs[0]&0xc0)) {
        if(m->word==128) return 1;
        if(m->regs[0]&64) return m->stall?2:0x42;
        return m->stall?0x103:0x83;
    }
    if(off==0x40) {
        assert(m->word<128);
        if(m->crc && m->word==20) m->regs[8]|=0x20;
        return 0x03020100U+(m->word++%64)*0x04040404U;
    }
    return m->regs[off/4];
}
static void write_reg(void *p,unsigned off,uint32_t v)
{
    struct model *m=p;
    uint32_t *r=m->regs;
    if(off==0x20) { r[8]&=~v;return; }
    if(off==0x40) {
        assert(m->word<128 && v==0x03020100U+(m->word%64)*0x04040404U);
        m->word++;
        return;
    }
    r[off/4]=v;
    if(off || !(v&0x8000) || m->stuck) return;
    ++m->commands;
    r[0]&=~0x8000U;
    r[4]=0;
    switch(v&63) {
    case 0: assert(v&0x400);break;
    case 8: r[4]=r[1];break;
    case 55: r[4]=32;break;
    case 41: r[4]=0xc0300000;break;
    case 2: assert(v&0x200);break;
    case 3: r[4]=0x12340000;break;
    case 9: assert(v&0x200);r[7]=1U<<30;r[6]=3;r[5]=0x12340000;break;
    case 7: assert(v&0x800);if(!m->busy) r[8]|=0x400;break;
    case 17: case 24:
        assert(r[15]==512 && r[20]==1 && r[1]==42);
        assert((v&0xc0)==((v&63)==17?64:128));m->word=0;break;
    case 13: r[4]=++m->syncs==3?0x900:0;break;
    default: assert(0);
    }
}
static int start(struct model *m,struct q9_sd *s)
{
    struct q9_sd_io io={m,reg,write_reg,ticks};
    return q9_sd_init(s,&io,250000000);
}
int main(void)
{
    struct model m={.ms=UINT32_MAX-26};
    struct q9_sd s;
    unsigned char bytes[513];
    assert(!start(&m,&s) && s.sectors==0x31235U*1024 && s.clock==25000000);
    assert(!q9_sd_read(&s,42,bytes+1));
    for(unsigned i=0;i<512;i++) assert(bytes[i+1]==(uint8_t)i);
    assert(!q9_sd_write(&s,42,bytes+1) && m.word==128 && m.syncs==3);
    unsigned n=m.commands;
    assert(q9_sd_write(&s,s.sectors,bytes)==Q9_SD_RANGE && n==m.commands);
    m.crc=1;
    assert(q9_sd_read(&s,42,bytes)==Q9_SD_CONTROLLER && !s.ready);
    assert(start(&(struct model){.stuck=1},&s)==Q9_SD_TIMEOUT);
    assert(start(&(struct model){.busy=1},&s)==Q9_SD_TIMEOUT);
    m=(struct model){.stall=1};
    assert(!start(&m,&s) && q9_sd_write(&s,42,bytes)==Q9_SD_TIMEOUT && !s.ready);
}
