#include "system.h"
#include "pc_clock.h"

static uint32_t acknowledge(void) { return 32; }
static void complete(uint32_t token) { (void)token; outb(0x20,0x20); }
static void arm(uint64_t deadline) { (void)deadline; outb(0x21,0xfe); }
static void stop(void) { outb(0x21,255); }

int q9a_ticker_start(uint32_t hz,struct q9a_ticker_ops *ops)
{
    uint64_t epoch;
    uint32_t rate;
    if(!ops || hz<19 || hz>1193182 || pc_calibrate(&epoch,&rate)) return -1;
    /* Remap both 8259s, unmask only IRQ0 when the scheduler arms it. */
    outb(0x20,0x11); outb(0xa0,0x11);
    outb(0x21,32); outb(0xa1,40);
    outb(0x21,4); outb(0xa1,2);
    outb(0x21,1); outb(0xa1,1);
    stop(); outb(0xa1,255);
    uint32_t divisor=(1193182+hz/2)/hz;
    outb(0x43,0x34); outb(0x40,divisor); outb(0x40,divisor>>8);
    ops->abi=Q9A_TICKER_ABI;
    ops->interrupt_id=32;
    ops->period=(uint64_t)rate*1000/hz;
    ops->acknowledge=acknowledge;
    ops->complete=complete;
    ops->arm=arm;
    ops->stop=stop;
    return 0;
}
