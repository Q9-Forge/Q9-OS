/* ARM64 instruction and register preservation probes. */
#pragma once
#include "../../core/module_format.h"

static inline void probe_fault(void)
{
    __asm__ volatile(".inst 0x00000000");
}

static inline int probe_intercept_frame(uint32_t pid)
{
    uint64_t flags, preserved;
    register uint64_t x0 __asm__("x0")=pid, x1 __asm__("x1")=900, x8 __asm__("x8")=Q9A_SEND;
    __asm__ volatile("mov x19, #1234; cmp x19, x19; svc #0; cset %0, eq; mov %1, x19"
        : "=r"(flags), "=r"(preserved), "+r"(x0), "+r"(x1) : "r"(x8) : "x19", "memory", "cc");
    return !x0 && flags == 1 && preserved == 1234;
}

static inline int probe_scheduled_frame(volatile uint32_t *count)
{
    register uint64_t a __asm__("x0")=0x1234, b __asm__("x1")=0x5678, c __asm__("x2")=0x9abc;
    __asm__ volatile("1: ldr w3,[%3]; cbz w3,1b" : "+r"(a), "+r"(b), "+r"(c) : "r"(count) : "x3", "memory", "cc");
    return a==0x1234 && b==0x5678 && c==0x9abc;
}
