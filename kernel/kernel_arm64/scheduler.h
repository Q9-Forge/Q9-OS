/* CPU-neutral OS-9 priority/aging policy; queue membership stays in runtime.c. */
#ifndef Q9A_SCHEDULER_H
#define Q9A_SCHEDULER_H
#include <stdint.h>
static inline int q9a_sched_eligible(uint16_t priority, uint16_t age, uint16_t minimum)
{ return priority>=minimum && age>=minimum; }
static inline uint16_t q9a_sched_age(uint16_t priority, uint16_t age, uint16_t minimum, uint16_t maximum)
{
    if (!q9a_sched_eligible(priority,age,minimum)) return age;
    if (maximum && priority>maximum) return priority;
    uint16_t limit=maximum?maximum:UINT16_MAX;
    return age<limit?(uint16_t)(age+1):limit;
}
#endif
