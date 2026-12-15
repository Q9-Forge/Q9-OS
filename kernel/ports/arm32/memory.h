#pragma once
#include "update.h"
#include <stdint.h>

/* The end of the uncached update section remains outside the image and
 * handoff routine. The first-level ARMv6 table is 16 KiB aligned. */
#define ZERO_BOOT_BASE 0x100000U
#define ZERO_MAILBOX_AREA 0x03ff0000U
#define ZERO_TABLE        0x03ffc000U
_Static_assert(Q9_UPDATE_JUMP + 4096 <= ZERO_MAILBOX_AREA, "restart overlaps mailbox");
_Static_assert(ZERO_MAILBOX_AREA + 4096 <= ZERO_TABLE, "mailbox overlaps page table");

static inline void zero_publish_code(void)
{
    __asm__ volatile(
        "mcr p15,0,%0,c7,c10,0\n" /* clean data to RAM */
        "mcr p15,0,%0,c7,c10,4\n"
        "mcr p15,0,%0,c7,c5,0\n"  /* invalidate instructions and branch targets */
        "mcr p15,0,%0,c7,c5,6\n"
        "mcr p15,0,%0,c7,c5,4" :: "r"(0) : "memory");
}
