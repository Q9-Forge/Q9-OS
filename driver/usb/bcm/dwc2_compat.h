/* BCM2711's DWC2 2.80a: explicitly arm EP0 after reset negotiation in FIFO mode.
 * TinyUSB's slave reset path sets STUPCNT but leaves endpoint activation alone.
 * Keep this compatibility path scoped to the observed core and non-DMA mode. */
#ifndef Q9_DWC2_COMPAT_H
#define Q9_DWC2_COMPAT_H
#include <stdint.h>
static inline int q9_dwc2_prime_ep0(volatile uint32_t *r)
{
    if(r[0x40/4]!=0x4f54280a || (r[0x08/4]&(1U<<5))) return 0;
    const uint32_t clear=3U|(1U<<21)|(1U<<27)|(1U<<30);
    r[0x900/4]=(r[0x900/4]&~clear)|(1U<<15);
    r[0xb10/4]=(3U<<29)|(1U<<19)|64U;
    r[0xb00/4]=(r[0xb00/4]&~clear)|(1U<<15)|(1U<<26)|(1U<<31);
    return 1;
}
#endif
