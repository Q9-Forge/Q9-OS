/* Property transactions are synchronous on CPU0. With the identity map
 * active, firmware sees only a fixed, uncached low-memory request buffer. */
#ifndef Q9_PI_MAILBOX_H
#define Q9_PI_MAILBOX_H
#include <stdint.h>
#include "memory_layout.h"
static inline int q9_pi_property_call(volatile uint32_t *message)
{
    uint64_t control;
    __asm__ volatile("mrs %0,sctlr_el1" : "=r"(control));
    unsigned size = message[0];
    if (size < 12 || size > Q9_PI_MAILBOX_BYTES || (size & 3))
        return 0;
    volatile uint32_t *buffer = message;
    if (control & 1) {
        buffer = (void *)(uintptr_t)Q9_PI_MAILBOX_BUFFER;
        for (unsigned i = 0; i < size / 4; ++i)
            buffer[i] = message[i];
    }
    uint32_t address = (uint32_t)(uintptr_t)buffer | 8;
    volatile uint32_t *status = (void *)(uintptr_t)0xfe00b898;
    for (unsigned timeout = 0; timeout < 10000000; timeout++) {
        if (*status & 0x80000000)
            continue;
        __asm__ volatile("dsb sy" ::: "memory");
        *(volatile uint32_t *)(uintptr_t)0xfe00b8a0 = address;
        for (unsigned wait = 0; wait < 10000000; wait++) {
            if ((*status & 0x40000000) || *(volatile uint32_t *)(uintptr_t)0xfe00b880 != address)
                continue;
            __asm__ volatile("dsb sy" ::: "memory");
            if (buffer != message)
                for (unsigned i = 0; i < size / 4; ++i)
                    message[i] = buffer[i];
            return message[1] == 0x80000000;
        }
        return 0;
    }
    return 0;
}
#endif
