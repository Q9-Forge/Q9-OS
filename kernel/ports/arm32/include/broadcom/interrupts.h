#pragma once
#include <stdint.h>
#include "host.h"
#include "defines.h"

/* TinyUSB masks the host line while updating its event queue. The CDC
 * device transport still polls, so leave its interrupt masked. */
static inline void BP_DisableIRQ(unsigned irq)
{
    *(volatile uint32_t *)0x2000b21c = 1U << irq;
    __asm__ volatile("mcr p15,0,%0,c7,c10,4" :: "r"(0) : "memory");
}
static inline void BP_EnableIRQ(unsigned irq)
{
    if (q9_pi_usb_host() && !zero_usb_poll_only) *(volatile uint32_t *)0x2000b210 = 1U << irq;
}
