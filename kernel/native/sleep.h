/* Native deadlines exclude the tick on which sleep was requested. */
#ifndef Q9A_SLEEP_H
#define Q9A_SLEEP_H
#include "../core/q9k_sleep.h"
static inline uint64_t q9a_sleep_delay(uint32_t request, uint32_t hz)
{
    uint32_t ticks = q9_sleep_ticks(request, hz, Q9_SLEEP_FLOOR);
    return ticks ? ticks - 1 : UINT64_MAX;
}
#endif
