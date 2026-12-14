#pragma once
#include <stdint.h>

/* BCM2835/2711 power manager watchdog, timeout in 1/65536 s units. */
static inline void q9_bcm_watchdog(uintptr_t peripherals, uint32_t timeout)
{
    volatile uint32_t *pm = (volatile uint32_t *)(peripherals + 0x100000);
    pm[0x24/4] = 0x5a000000U | timeout;
    pm[0x1c/4] = 0x5a000020U;
}
