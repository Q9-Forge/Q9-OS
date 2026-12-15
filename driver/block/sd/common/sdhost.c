/* SDHCI 3.0, one-bit, default speed, programmed I/O. Single-sector transfers.
 * Register layout: SD Association Host Controller Simplified Specification.
 * The BCM2711 EMMC2 controller requires 32-bit register accesses.
 */
#include "sdhost.h"
#define BLOCK 0x04
#define ARG 0x08
#define CMD 0x0c
#define RESP 0x10
#define DATA 0x20
#define STATE 0x24
#define CONTROL0 0x28
#define CONTROL1 0x2c
#define IRQ 0x30
#define MASK 0x34
#define ENABLE 0x38
#define CONTROL2 0x3c
#define R1 ((2U<<16)|(1U<<19)|(1U<<20))
#define R1B ((3U<<16)|(1U<<19)|(1U<<20))
#define R2 ((1U<<16)|(1U<<19))
#define R3 (2U<<16)
#define ERRORS 0xffff8000U
#define CARD_ERRORS 0xfdffe008U
static uint32_t rd(struct q9_sd *s,unsigned r) { return s->io.read(s->io.context,r); }
static void wr(struct q9_sd *s,unsigned r,uint32_t v) { s->io.write(s->io.context,r,v); }
static uint32_t now(struct q9_sd *s) { return s->io.millis(s->io.context); }
static int fail(struct q9_sd *s,int error) { s->ready=0;s->error=error;return error; }
static void delay(struct q9_sd *s,uint32_t ms) { uint32_t t=now(s);while((uint32_t)(now(s)-t)<ms) {} }
static int wait_bits(struct q9_sd *s,unsigned reg,uint32_t mask,uint32_t value)
{
    uint32_t t=now(s);
    do { if((rd(s,reg)&mask)==value) return 0; } while((uint32_t)(now(s)-t)<1000);
    return fail(s,Q9_SD_TIMEOUT);
}
static int interrupt(struct q9_sd *s,uint32_t wanted)
{
    uint32_t t=now(s);
    do {
        uint32_t irq=rd(s,IRQ);s->last_irq=irq;
        if(irq&ERRORS) return fail(s,Q9_SD_CONTROLLER);
        if(irq&wanted) { wr(s,IRQ,wanted);return 0; }
    } while((uint32_t)(now(s)-t)<1000);
    return fail(s,Q9_SD_TIMEOUT);
}
static int command(struct q9_sd *s,unsigned index,uint32_t arg,uint32_t flags)
{
    s->last_command=index;s->last_irq=0;s->last_response=0;
    if(wait_bits(s,STATE,3,0)) return s->error;
    wr(s,IRQ,0xffffffff);wr(s,ARG,arg);wr(s,CMD,(index<<24)|flags);
    if(interrupt(s,1)) return s->error;
    s->last_response=rd(s,RESP);
    if((flags&(3U<<16))==(3U<<16) && interrupt(s,2)) return s->error;
    return 0;
}
static int r1(struct q9_sd *s,unsigned index,uint32_t arg,uint32_t flags)
{
    if(command(s,index,arg,flags)) return s->error;
    return s->last_response&CARD_ERRORS?fail(s,Q9_SD_RESPONSE):0;
}
static int clock_rate(struct q9_sd *s,uint32_t hz)
{
    /* SDHCI v3 divisor is even (2..2046), encoded as divisor/2. */
    uint32_t div=(uint32_t)(((uint64_t)s->base_clock+2*hz-1)/(2*hz));
    if(!div || div>1023) return fail(s,Q9_SD_UNSUPPORTED);
    wr(s,CONTROL1,rd(s,CONTROL1)&~4U);
    wr(s,CONTROL1,(11U<<16)|((div&255)<<8)|((div>>8)<<6)|1);
    if(wait_bits(s,CONTROL1,2,2)) return s->error;
    wr(s,CONTROL1,rd(s,CONTROL1)|4);s->clock=s->base_clock/(2*div);delay(s,2);return 0;
}
int q9_sd_init(struct q9_sd *s,const struct q9_sd_io *io,uint32_t hz)
{
    *s=(struct q9_sd){.io=*io,.base_clock=hz};
    if(hz<400000 || hz>1000000000) return fail(s,Q9_SD_UNSUPPORTED);
    /* Firmware has already selected the dedicated SD pins. Reset the host,
     * remove bus power, and start the card in 3.3V default-speed mode. */
    wr(s,CONTROL1,1U<<24);
    if(wait_bits(s,CONTROL1,7U<<24,0)) return s->error;
    wr(s,ENABLE,0);wr(s,MASK,0xffffffff);wr(s,CONTROL2,0);
    wr(s,CONTROL0,0);delay(s,10);wr(s,CONTROL0,0xf00);delay(s,10);
    if(wait_bits(s,STATE,1U<<16,1U<<16) || clock_rate(s,400000)) return s->error;
    if(command(s,0,0,0) || command(s,8,0x1aa,R1)) return s->error;
    if((s->last_response&0xfff)!=0x1aa) return fail(s,Q9_SD_UNSUPPORTED);
    uint32_t start=now(s);
    for(;;) {
        if(r1(s,55,0,R1)) return s->error;
        if(!(s->last_response&32)) return fail(s,Q9_SD_RESPONSE);
        /* Request high capacity, 3.2-3.4V; never request 1.8V switching. */
        if(command(s,41,0x40300000,R3)) return s->error;
        s->ocr=s->last_response;
        if(s->ocr&0x80000000) break;
        if((uint32_t)(now(s)-start)>=2000) return fail(s,Q9_SD_TIMEOUT);
        delay(s,10);
    }
    if(!(s->ocr&0x40000000)) return fail(s,Q9_SD_UNSUPPORTED);
    if(command(s,2,0,R2) || command(s,3,0,R1)) return s->error;
    if((s->last_response&0xe000) || !(s->last_response&0xffff0000)) return fail(s,Q9_SD_RESPONSE);
    s->rca=s->last_response&0xffff0000;
    if(command(s,9,s->rca,R2)) return s->error;
    /* SDHCI strips the bottom CRC byte of a 136-bit response: CSD bits
     * 127:126 are RESP3[23:22], C_SIZE[69:48] is RESP1[29:8]. */
    if(((rd(s,RESP+12)>>22)&3)!=1) return fail(s,Q9_SD_UNSUPPORTED);
    s->sectors=((uint64_t)((rd(s,RESP+4)>>8)&0x3fffff)+1)*1024;
    if(r1(s,7,s->rca,R1B) || clock_rate(s,25000000)) return s->error;
    s->ready=1;return 0;
}
int q9_sd_read(struct q9_sd *s,uint64_t sector,void *buffer)
{
    if(!s->ready || !buffer || sector>=s->sectors || sector>UINT32_MAX) return Q9_SD_RANGE;
    wr(s,BLOCK,(1U<<16)|512);
    if(r1(s,17,(uint32_t)sector,R1|(1U<<21)|(1U<<4)) || interrupt(s,1U<<5)) return s->error;
    unsigned char *out=buffer;
    for(unsigned i=0;i<512;i+=4) {
        uint32_t v=rd(s,DATA);
        for(unsigned j=0;j<4;j++) out[i+j]=(unsigned char)(v>>(j*8));
    }
    if(interrupt(s,2)) return s->error;
    return 0;
}
int q9_sd_sync(struct q9_sd *s)
{
    if(!s->ready) return Q9_SD_RANGE;
    uint32_t start=now(s);
    do {
        if(r1(s,13,s->rca,R1)) return s->error;
        if((s->last_response&0x1f00)==0x900) return 0; /* ready, TRAN state */
    } while((uint32_t)(now(s)-start)<1000);
    return fail(s,Q9_SD_TIMEOUT);
}
#if !Q9_SD_READ_ONLY
int q9_sd_write(struct q9_sd *s,uint64_t sector,const void *buffer)
{
    if(!s->ready || !buffer || sector>=s->sectors || sector>UINT32_MAX) return Q9_SD_RANGE;
    wr(s,BLOCK,(1U<<16)|512);
    if(r1(s,24,(uint32_t)sector,R1|(1U<<21)) || interrupt(s,1U<<4)) return s->error;
    const unsigned char *in=buffer;
    for(unsigned i=0;i<512;i+=4) {
        uint32_t v=0;for(unsigned j=0;j<4;j++) v|=(uint32_t)in[i+j]<<(j*8);
        wr(s,DATA,v);
    }
    if(interrupt(s,2)) return s->error;
    return q9_sd_sync(s);
}
#endif
