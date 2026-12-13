/* Decode a Q$Sleep request before applying the runtime's wakeup convention. */
#ifndef Q9K_SLEEP_H
#define Q9K_SLEEP_H
#include <stdint.h>

enum q9_sleep_rounding { Q9_SLEEP_FLOOR, Q9_SLEEP_CEILING };

static inline uint32_t q9_sleep_ticks(uint32_t request, uint32_t hz,
                                      enum q9_sleep_rounding rounding)
{
    if (!(request & 0x80000000U)) return request;
    uint32_t fraction = request & 0x7fffffffU;
    if (!fraction && rounding == Q9_SLEEP_FLOOR) return 0;
    uint64_t scaled = (uint64_t)fraction * hz;
    if (rounding == Q9_SLEEP_CEILING) scaled += 255;
    scaled >>= 8;
    if (!scaled) return 1;
    return scaled > UINT32_MAX ? UINT32_MAX : (uint32_t)scaled;
}
#endif
