#pragma once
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
#include "host_io.h"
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
static int sdhci_start(struct q9_sd *s,const struct q9_sd_io *io,uint32_t hz,int removable)
{
    *s=(struct q9_sd){.io=*io,.base_clock=hz};
    if(hz<400000 || hz>1000000000) return fail(s,Q9_SD_UNSUPPORTED);
    /* Firmware has already selected the dedicated SD pins. Reset the host,
     * remove bus power, and start the card in 3.3V default-speed mode. */
    wr(s,CONTROL1,1U<<24);
    if(wait_bits(s,CONTROL1,7U<<24,0)) return s->error;
    wr(s,ENABLE,0);wr(s,MASK,0xffffffff);wr(s,CONTROL2,0);
    wr(s,CONTROL0,0);delay(s,10);wr(s,CONTROL0,0xf00);delay(s,10);
    if(removable && wait_bits(s,STATE,1U<<16,1U<<16)) return s->error;
    return clock_rate(s,400000);
}
