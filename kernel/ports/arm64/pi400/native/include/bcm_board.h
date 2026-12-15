#pragma once
#include <stdint.h>
static uint64_t frequency;
static inline void q9_bcm_barrier(void)
{ __asm__ volatile("dsb sy" ::: "memory"); }
static inline void q9_bcm_clock_init(void)
{ __asm__ volatile("mrs %0,cntfrq_el0":"=r"(frequency)); }
static inline uint32_t q9_bcm_millis(void)
{
    uint64_t now;
    __asm__ volatile("mrs %0,cntpct_el0":"=r"(now));
    return (uint32_t)(now/(frequency/1000));
}
