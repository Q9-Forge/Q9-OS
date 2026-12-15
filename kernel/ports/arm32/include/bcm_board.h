#pragma once
#include <stdint.h>
static inline void q9_bcm_barrier(void)
{ __asm__ volatile("mcr p15,0,%0,c7,c10,4" :: "r"(0) : "memory"); }
static inline void q9_bcm_clock_init(void) {}
static inline uint32_t q9_bcm_millis(void)
{
    volatile uint32_t *timer = (volatile uint32_t *)0x20003004;
    uint32_t hi, lo;
    do {
        hi = timer[1];
        lo = timer[0];
    } while (timer[1] != hi);
    return (uint32_t)((((uint64_t)hi << 32) | lo) / 1000);
}
