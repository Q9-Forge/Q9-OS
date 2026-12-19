#pragma once
#include "port_io.h"

static inline uint64_t pc_cycles(void)
{
    uint32_t hi, lo;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

/* Calibrate against PIT channel 2 without changing the scheduler timer.
 * Controller reset runs with interrupts masked, so ticks cannot drive waits. */
static int pc_calibrate(uint64_t *epoch, uint32_t *cycles_ms)
{
    uint8_t saved = inb(0x61);
    if (saved & 3) return -1;
    outb(0x43, 0xb0);
    outb(0x42, 11932 & 255);
    outb(0x42, 11932 >> 8);
    uint64_t start = pc_cycles();
    outb(0x61, saved | 1);
    unsigned retries = 1000000;
    while (!(inb(0x61) & 32) && retries) --retries;
    *epoch = pc_cycles();
    outb(0x61, saved);
    if (!retries || *epoch - start > UINT32_MAX) return -1;
    *cycles_ms = (uint32_t)(*epoch - start) / 10;
    return *cycles_ms >= 1000 ? 0 : -1;
}
