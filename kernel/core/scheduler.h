/* CPU-neutral OS-9 priority/aging policy; queue membership stays in runtime.c. */
#ifndef Q9A_SCHEDULER_H
#define Q9A_SCHEDULER_H
#include <stdint.h>
/* Saturate the increment without demoting a task already above the cap. */
static inline uint16_t q9_sched_increment(uint16_t age, uint16_t maximum)
{
    uint16_t limit = maximum ? maximum : UINT16_MAX;
    return age < limit ? (uint16_t)(age + 1) : age;
}

static inline int q9a_sched_eligible(uint16_t priority, uint16_t age, uint16_t minimum)
{ return priority>=minimum && age>=minimum; }
static inline uint16_t q9a_sched_age(uint16_t priority, uint16_t age, uint16_t minimum, uint16_t maximum)
{
    if (!q9a_sched_eligible(priority,age,minimum)) return age;
    if (maximum && priority>maximum) return priority;
    if (maximum && age > maximum) return maximum;
    return q9_sched_increment(age, maximum);
}
#endif
