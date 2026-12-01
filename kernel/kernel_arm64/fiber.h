/* Private EL1 continuation context; system modules use general registers only. */
#ifndef Q9A_FIBER_H
#define Q9A_FIBER_H
#include <stdint.h>
struct q9a_fiber { uint64_t saved[12],sp,argument; };
_Static_assert(sizeof(struct q9a_fiber)==112,"context.S fiber layout");
typedef void (*q9a_fiber_switch)(struct q9a_fiber *,const struct q9a_fiber *);
#endif
