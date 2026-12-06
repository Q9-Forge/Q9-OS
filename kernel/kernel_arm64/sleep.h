/* OS-9 sleep requests: zero is indefinite; one yields; n waits n-1 ticks. */
#ifndef Q9A_SLEEP_H
#define Q9A_SLEEP_H
#include <stdint.h>
#if !defined(Q9K_BASE_H) && !defined(Q9K_HEADER_ONLY) && !defined(Q9K_EXTERNAL_LINKAGE)
#define Q9K_HEADER_ONLY
#endif
#include "../kernel_common/q9k_time.h"

static inline uint64_t q9a_sleep_delay(uint32_t request, uint32_t hz)
{
    uint32_t ticks = 0U;

    if (!q9k_sleep_ticks(request, hz, &ticks))
        return UINT64_MAX;
    return (uint64_t)ticks;
}
#endif
