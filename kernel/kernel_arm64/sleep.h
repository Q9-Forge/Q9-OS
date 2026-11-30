/* OS-9 sleep requests: zero is indefinite; one yields; n waits n-1 ticks. */
#ifndef Q9A_SLEEP_H
#define Q9A_SLEEP_H
#include <stdint.h>
static inline uint64_t q9a_sleep_delay(uint32_t request, uint32_t hz)
{
    uint64_t count = request;
    if (request & 0x80000000U) {
        count = request & 0x7fffffffU;
        if (!count) return UINT64_MAX;
        count = count * hz / 256;
        if (!count) count = 1;
        if (count > UINT32_MAX) count = UINT32_MAX;
    }
    return count ? count - 1 : UINT64_MAX;
}
#endif
