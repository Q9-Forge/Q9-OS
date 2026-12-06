/* CPU-neutral OS-9 priority/aging policy; queue membership stays in runtime.c. */
#ifndef Q9A_SCHEDULER_H
#define Q9A_SCHEDULER_H
#include <stdint.h>
#if !defined(Q9K_BASE_H) && !defined(Q9K_HEADER_ONLY) && !defined(Q9K_EXTERNAL_LINKAGE)
#define Q9K_HEADER_ONLY
#endif
#include "../kernel_common/q9k_sched.h"

static inline int q9a_sched_eligible(uint16_t priority, uint16_t age, uint16_t minimum)
{
    return q9k_sched_eligible(priority, age, minimum);
}

static inline uint16_t q9a_sched_age(uint16_t priority, uint16_t age,
                                     uint16_t minimum, uint16_t maximum)
{
    return q9k_sched_age_step(priority, age, minimum, maximum);
}
#endif
