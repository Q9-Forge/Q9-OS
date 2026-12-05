/* Scripted SDHCI card: verify command sequence, response extraction, PIO,
 * bounded failures, address limits, and write completion before return. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../../../driver/block/pi400/sdhost.h"
struct model {
    uint32_t regs[64],time,commands,word,lba,csize;
    int acmds,stuck,crc,bad_echo,bad_csd,card_error,remove,transfer_error,slow;
    unsigned write_word,status_reads,busy_forever;
    unsigned char written[512];
};
static uint32_t read_reg(void *p,unsigned off)
{
    struct model *m=p;
    if(off==0x24) return m->remove?0:1U<<16;
    if(off==0x20) {
        assert(m->word<128);uint32_t v=0;
        for(unsigned j=0;j<4;j++) v|=(uint32_t)(unsigned char)(m->word*4+j)<<(j*8);
        m->word++;
        if(m->word==128) m->regs[0x30/4]|=m->transfer_error?0x108000:2;
        return v;
    }
    return m->regs[off/4];
}
static void write_reg(void *p,unsigned off,uint32_t value)
{
    struct model *m=p;
    if(off==0x20) {
        assert(m->write_word<128);
        for(unsigned j=0;j<4;j++) m->written[m->write_word*4+j]=(unsigned char)(value>>(j*8));
        if(++m->write_word==128) m->regs[0x30/4]|=m->transfer_error?0x108000:2;
        return;
    }
    if(off==0x30) { m->regs[off/4]&=~value;return; }
    m->regs[off/4]=value;
    if(off==0x2c) {
        if(value&(1U<<24)) { if(!m->stuck) m->regs[off/4]=0; }
        else if(value&1) m->regs[off/4]|=2;
    }
    if(off!=0xc) return;
    unsigned cmd=value>>24;uint32_t arg=m->regs[8/4];m->commands++;
    m->regs[0x30/4]=m->crc?0x28000:1;m->regs[0x10/4]=0;
    switch(cmd) {
    case 0:assert(arg==0);break;
    case 8:assert(arg==0x1aa);m->regs[0x10/4]=m->bad_echo?0:0x1aa;break;
    case 55:assert(arg==0);m->regs[0x10/4]=32;break;
    case 41:
        assert(arg==0x40300000);m->acmds++;
        m->regs[0x10/4]=(m->acmds>1 && !m->slow)?0xc0300000:0x40300000;break;
    case 2:break;
    case 3:m->regs[0x10/4]=0x12340000;break;
    case 9:
        assert(arg==0x12340000);m->regs[0x1c/4]=m->bad_csd?0:1U<<22;
        m->regs[0x14/4]=m->csize<<8;break;
    case 7:assert(arg==0x12340000);m->regs[0x30/4]|=2;break;
    case 13:
        assert(arg==0x12340000);m->status_reads++;
        m->regs[0x10/4]=m->busy_forever || m->status_reads<3?0xe00:0x900;break;
    case 24:
        assert((value&0x200010)==0x200000 && m->regs[4/4]==0x10200);
        m->write_word=0;m->status_reads=0;m->lba=arg;m->regs[0x30/4]|=16;break;
    case 17:
        assert(value&0x200010);assert(m->regs[4/4]==0x10200);
        m->lba=arg;m->word=0;m->regs[0x30/4]|=32;
        if(m->card_error) m->regs[0x10/4]=1U<<30;
        break;
    default:assert(!"Unexpected command, including erase");
    }
}
static uint32_t millis(void *p) { return ((struct model *)p)->time++; }
static int init(struct model *m,struct q9_sd *s)
{ const struct q9_sd_io io={m,read_reg,write_reg,millis};return q9_sd_init(s,&io,100000000); }
int main(void)
{
    struct model m={.csize=0x12345};struct q9_sd s;
    assert(!init(&m,&s));assert(s.ready && s.clock==25000000);
    assert(s.sectors==UINT64_C(0x12346)*1024 && m.acmds==2);
    unsigned char data[514];memset(data,0xaa,sizeof(data));
    assert(!q9_sd_read(&s,42,data+1));assert(m.lba==42 && m.word==128);
    assert(data[0]==0xaa && data[513]==0xaa);
    for(unsigned i=0;i<512;i++) assert(data[i+1]==(unsigned char)i);
    uint32_t n=m.commands;
    assert(q9_sd_read(&s,s.sectors,data)==Q9_SD_RANGE);
    assert(q9_sd_read(&s,UINT64_MAX,data)==Q9_SD_RANGE);
    assert(q9_sd_read(&s,0,0)==Q9_SD_RANGE && m.commands==n);
    m.card_error=1;assert(q9_sd_read(&s,0,data)==Q9_SD_RESPONSE && !s.ready && !m.word);
    m=(struct model){.csize=0x3fffff};assert(!init(&m,&s));
    assert(s.sectors==UINT64_C(0x100000000));assert(!q9_sd_read(&s,UINT32_MAX,data));
    assert(m.lba==UINT32_MAX);m.transfer_error=1;
    assert(q9_sd_read(&s,0,data)==Q9_SD_CONTROLLER && !s.ready);
    m=(struct model){.stuck=1};assert(init(&m,&s)==Q9_SD_TIMEOUT && m.time<1100);
    m=(struct model){.crc=1};assert(init(&m,&s)==Q9_SD_CONTROLLER && s.last_irq==0x28000);
    m=(struct model){.bad_echo=1};assert(init(&m,&s)==Q9_SD_UNSUPPORTED);
    m=(struct model){.bad_csd=1};assert(init(&m,&s)==Q9_SD_UNSUPPORTED);
    m=(struct model){.remove=1};assert(init(&m,&s)==Q9_SD_TIMEOUT && !m.commands);
    m=(struct model){.slow=1};assert(init(&m,&s)==Q9_SD_TIMEOUT && m.time<2200);
    m=(struct model){.time=UINT32_MAX-100};assert(!init(&m,&s));
    for(unsigned i=0;i<512;i++) data[i+1]=(unsigned char)(i*17);
    assert(!q9_sd_write(&s,7,data+1) && m.lba==7 && m.status_reads==3);
    assert(!memcmp(m.written,data+1,512));n=m.commands;
    assert(q9_sd_write(&s,s.sectors,data)==Q9_SD_RANGE && m.commands==n);
    m.busy_forever=1;assert(q9_sd_write(&s,8,data)==Q9_SD_TIMEOUT && !s.ready);
    puts("SDHCI initialization, PIO reads/writes, boundaries and failure tests passed");
}
