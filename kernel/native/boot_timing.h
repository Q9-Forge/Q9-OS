/* Optional early console trace. Loader and kernel use the same hardware clock. */
#ifndef Q9_BOOT_TIMING_H
#define Q9_BOOT_TIMING_H
#if Q9_BOOT_TIMING
#include "q9k64_arch.h"
static inline void boot_stamp(void (*put)(const char *), const char *stage, uint64_t hz, uint64_t ticks)
{
    if (hz < 1000) return;
    uint64_t ms = ticks / hz * 1000 + ticks % hz * 1000 / hz;
    char digits[21], *p = digits + sizeof digits;
    *--p = 0;
    do { *--p = '0' + ms % 10; ms /= 10; } while (ms);
    put("Boot ms "); put(p); put(" "); put(stage); put("\r\n");
}
static inline void boot_mark(void (*put)(const char *), const char *stage, uint64_t hz)
{ boot_stamp(put, stage, hz, q9k64_counter()); }
#else
#define boot_mark(put, stage, hz) ((void)0)
#endif
#endif
