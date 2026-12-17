#include "../../network/brcm/chip.h"
#include <assert.h>

struct model {
    uint32_t regs[16],ms,tries,reads;
    unsigned step;
    unsigned device,functions;
    int silicon,no_ready,no_clock,no_data,no_complete,wrong_chip,bad_r5;
    int absent,slow,bad,range,short_tuple,missing;
};
static uint32_t reg(void *p,unsigned offset)
{
    struct model *m=p;
    return m->regs[offset/4];
}
static uint32_t ticks(void *p) { return ((struct model *)p)->ms++; }
static void write_reg(void *p,unsigned offset,uint32_t value)
{
    struct model *m=p;
    uint32_t *r=m->regs;
    if(offset==0x30) { r[12]&=~value;return; }
    r[offset/4]=value;
    if(offset==0x2c) r[11]=(value&1)?value|2:0;
    if(offset!=12) return;
    uint32_t arg=r[2];
    r[12]=1;
    switch(value>>24) {
    case 0: assert(!arg);break;
    case 5:
        if(m->absent) { r[12]=0x18000;break; }
        assert(arg==(m->tries?0x300000U:0));
        r[4]=0x20300000;
        if(++m->tries>=3 && !m->slow) r[4]|=0x80000000U;
        break;
    case 3: r[4]=0x12340000;break;
    case 7: assert(arg==0x12340000);r[4]=0;r[12]|=2;break;
    case 53:
        assert(m->silicon && m->step==9);
        assert(arg==0x15000004 && r[1]==0x10004);
        assert(value==0x353a0010);
        r[4]=m->bad_r5?0x100:0;
        r[8]=m->wrong_chip?0xffffffff:m->device?0x15294345:0x1541a9a6;
        if(!m->no_data) r[12]|=32;
        if(!m->no_complete) r[12]|=2;
        m->step++;
        break;
    case 52: {
        if(m->silicon) {
            /* Preserve previously enabled functions and check the F1 window. */
            static const uint32_t expected[]={
                2<<9,0x80000406U,3<<9,0x92001c28U,0x12001c00,
                0x92001c21U,0x92001400U,0x92001600U,0x92001818U
            };
            assert(m->step<9 && arg==expected[m->step]);
            r[4]=0;
            if(m->step==0) r[4]=4;
            if(m->step==2) { if(m->no_ready) break; r[4]=2; }
            if(m->step==4) { r[4]=0x28; if(m->no_clock) break; r[4]|=0x40; }
            m->step++;
            break;
        }
        /* Function 0, read only, no RAW flag or reserved bits. */
        assert(!(arg&~(0x1ffffU<<9)));
        unsigned addr=arg>>9;
        m->reads++;
        static const uint8_t cis[]={0,0x21,1,7,0x20,4,0xd0,2,0xa6,0xa9};
        if(m->bad) r[4]=0x800;
        else if(addr==0) r[4]=0x32;
        else if(addr==9 || addr==11) r[4]=(m->range && addr==11)?2:0;
        else if(addr==10) r[4]=m->range?0xff:0x10;
        else if(m->missing) r[4]=0;
        else if(addr==0x1005 && m->short_tuple) r[4]=3;
        else {
            assert(addr>=0x1000 && addr<0x1000+sizeof cis);
            r[4]=cis[addr-0x1000];
        }
        break;
    }
    default: assert(0);
    }
}
static int probe(struct model *m)
{
    struct q9_sd host;
    struct q9_sdio_id id;
    struct q9_sd_io io={m,reg,write_reg,ticks};
    int e=q9_sdio_discover(&host,&io,100000000,&id);
    if(!e) {
        assert(id.vendor==0x02d0 && id.device==0xa9a6);
        assert(id.functions==2 && id.revision==0x32);
    } else assert(!id.vendor && !id.device);
    assert(m->reads<=68 && m->tries<110);
    return e;
}
static int chip_probe(struct model *m)
{
    m->silicon=1;
    struct q9_sd host={.io={m,reg,write_reg,ticks}};
    struct q9_sdio_id id={0x02d0,m->device?m->device:0xa9a6,m->functions?m->functions:2,0x32};
    uint32_t chip=0;
    int e=q9_brcm_chip(&host,&id,&chip);
    if(!e) assert(chip==(m->device?0x15294345:0x1541a9a6) && m->step==10);
    else assert(!chip);
    return e;
}
int main(void)
{
    struct q9_sd host={0};
    uint32_t value=0;
    assert(q9_brcm_chip(&host,&(struct q9_sdio_id){0},&value)==Q9_SD_UNSUPPORTED);
    assert(q9_sdio_read32(&host,1,0x1fffe,&value)==Q9_SD_RANGE);
    assert(q9_sdio_write8(&host,8,0,0)==Q9_SD_RANGE);
    assert(!chip_probe(&(struct model){.ms=UINT32_MAX-12}));
    assert(!chip_probe(&(struct model){.device=BRCM_SDIO_43455}));
    assert(!chip_probe(&(struct model){.device=BRCM_SDIO_4345}));
    assert(!chip_probe(&(struct model){.device=BRCM_SDIO_43430,.functions=3}));
    assert(chip_probe(&(struct model){.device=BRCM_SDIO_43430})==Q9_SD_RESPONSE);
    assert(chip_probe(&(struct model){.device=BRCM_SDIO_43455,.wrong_chip=1})==Q9_SD_RESPONSE);
    assert(chip_probe(&(struct model){.device=0xffff})==Q9_SD_UNSUPPORTED);
    assert(chip_probe(&(struct model){.no_ready=1})==Q9_SD_TIMEOUT);
    assert(chip_probe(&(struct model){.no_clock=1})==Q9_SD_TIMEOUT);
    assert(chip_probe(&(struct model){.no_data=1})==Q9_SD_TIMEOUT);
    assert(chip_probe(&(struct model){.no_complete=1})==Q9_SD_TIMEOUT);
    assert(chip_probe(&(struct model){.wrong_chip=1})==Q9_SD_RESPONSE);
    assert(chip_probe(&(struct model){.bad_r5=1})==Q9_SD_RESPONSE);
    assert(!probe(&(struct model){.ms=UINT32_MAX-24}));
    assert(probe(&(struct model){.absent=1})==Q9_SD_CONTROLLER);
    assert(probe(&(struct model){.slow=1})==Q9_SD_TIMEOUT);
    assert(probe(&(struct model){.bad=1})==Q9_SD_RESPONSE);
    assert(probe(&(struct model){.range=1})==Q9_SD_RANGE);
    assert(probe(&(struct model){.short_tuple=1})==Q9_SD_RESPONSE);
    assert(probe(&(struct model){.missing=1})==Q9_SD_UNSUPPORTED);
}
