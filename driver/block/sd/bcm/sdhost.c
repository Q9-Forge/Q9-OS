/* BCM2835 non-SDHCI SDHOST. One-bit, single-sector PIO.
 * Register definitions cross-checked against Linux drivers/mmc/host/bcm2835.c
 * and the QEMU hw/sd/bcm2835_sdhost.c device model. */
#include "../common/sdhost.h"
#include "../common/host_io.h"

enum {
    CMD=0, ARG=4, TIMEOUT=8, DIV=12, RESP=16, STATUS=32, POWER=48,
    EDM=52, CONFIG=56, BYTES=60, DATA=64, BLOCKS=80,
    NEW=0x8000, FAILED=0x4000, BUSY=0x800, NO_REPLY=0x400, LONG=0x200,
    WRITE=0x80, READ=0x40, ERRORS=0xf8, BUSY_DONE=0x400,
    R1=0, R1B=BUSY, R2=LONG, R3=0
};

static int status(struct q9_sd *s)
{
    s->last_irq=rd(s,STATUS);
    if(s->last_irq&0xc0) return fail(s,Q9_SD_TIMEOUT);
    if(s->last_irq&ERRORS) return fail(s,Q9_SD_CONTROLLER);
    return 0;
}
static int command(struct q9_sd *s,unsigned index,uint32_t arg,uint32_t flags)
{
    s->last_command=index;
    s->last_response=0;
    wr(s,STATUS,0x7f8);
    wr(s,ARG,arg);
    wr(s,CMD,NEW|flags|index|(index ? 0 : NO_REPLY));
    uint32_t start=now(s),cmd;
    do {
        cmd=rd(s,CMD);
        if(status(s)) return s->error;
        if(!(cmd&NEW) && (!(flags&BUSY) || (s->last_irq&BUSY_DONE))) {
            if(cmd&FAILED) return fail(s,Q9_SD_CONTROLLER);
            s->last_response=rd(s,RESP);
            return 0;
        }
    } while((uint32_t)(now(s)-start)<1000);
    return fail(s,Q9_SD_TIMEOUT);
}
static int clock_rate(struct q9_sd *s,uint32_t hz)
{
    uint32_t divisor=(s->base_clock+hz-1)/hz;
    if(divisor<2) divisor=2;
    if(divisor>2049) return fail(s,Q9_SD_UNSUPPORTED);
    wr(s,DIV,divisor-2);
    s->clock=s->base_clock/divisor;
    delay(s,2);
    return 0;
}
static uint32_t csd(struct q9_sd *s,unsigned word) { return rd(s,RESP+4*word); }
#include "../common/card.h"

int q9_sd_init(struct q9_sd *s,const struct q9_sd_io *io,uint32_t hz)
{
    *s=(struct q9_sd){.io=*io,.base_clock=hz};
    if(hz<400000 || hz>1000000000) return fail(s,Q9_SD_UNSUPPORTED);
    wr(s,POWER,0);
    wr(s,CMD,0);
    wr(s,ARG,0);
    wr(s,TIMEOUT,0xf00000);
    wr(s,CONFIG,0);
    wr(s,BYTES,0);
    wr(s,BLOCKS,0);
    /* Four-word watermarks avoid full FIFO stalls on early silicon. */
    wr(s,EDM,(rd(s,EDM)&~(1023U<<9))|(4<<9)|(4<<14));
    delay(s,20);
    wr(s,POWER,1);
    delay(s,20);
    wr(s,CONFIG,(1<<10)|(1<<3)|(1<<1)); /* busy event, slow card, wide internal bus */
    if(clock_rate(s,400000)) return s->error;
    return identify(s);
}

static int transfer(struct q9_sd *s,uint64_t sector,uint8_t *out,const uint8_t *in)
{
    if(!valid_sector(s,sector,out ? out : in)) return Q9_SD_RANGE;
    wr(s,BYTES,512);
    wr(s,BLOCKS,1);
    if(r1(s,out ? 17 : 24,(uint32_t)sector,out ? READ : WRITE)) return s->error;
    uint32_t start=now(s);
    unsigned words=0;
    for(;;) {
        uint32_t edm=rd(s,EDM);
        if(status(s)) return s->error;
        unsigned count=(edm>>4)&31, state=edm&15;
        if(count>16) return fail(s,Q9_SD_CONTROLLER);
        if(words==128 && !count) {
            if(state<=1) return 0;
            /* Single-block transfers can leave the FSM expecting another block. */
            if(state==(out ? 4U : 10U)) wr(s,EDM,edm|(1U<<19));
        }
        unsigned available=out ? count : 16-count;
        while(available && words<128) {
            unsigned offset=words++*4;
            if(out) {
                uint32_t v=rd(s,DATA);
                for(unsigned i=0;i<4;i++) out[offset+i]=(uint8_t)(v>>(8*i));
            } else {
                uint32_t v=0;
                for(unsigned i=0;i<4;i++) v|=(uint32_t)in[offset+i]<<(8*i);
                wr(s,DATA,v);
            }
            --available;
        }
        if((uint32_t)(now(s)-start)>=1000) return fail(s,Q9_SD_TIMEOUT);
    }
}
int q9_sd_read(struct q9_sd *s,uint64_t sector,void *buffer)
{ return transfer(s,sector,buffer,0); }
#if !Q9_SD_READ_ONLY
int q9_sd_write(struct q9_sd *s,uint64_t sector,const void *buffer)
{
    if(transfer(s,sector,0,buffer)) return s->error ? s->error : Q9_SD_RANGE;
    return q9_sd_sync(s);
}
#endif
