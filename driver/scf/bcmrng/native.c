#include "q9raw.h"
#include "q9errno.h"
#include "rng200.h"
static uint32_t millis(void)
{
    uint64_t now,hz;
    __asm__ volatile("mrs %0,cntpct_el0":"=r"(now));
    __asm__ volatile("mrs %0,cntfrq_el0":"=r"(hz));
    return now/(hz/1000);
}
int64_t q9a_driver_dispatch(void *state,uint64_t op,uintptr_t unit,uintptr_t b)
{
    (void)state;
    if(op==Q9D_START || op==Q9D_STOP || op==Q9_RAW_CLOSE) return 0;
    if(unit) return -Q9_ERR_BPNAM;
    if(op==Q9_RAW_OPEN) return b==1?0:-Q9_ERR_BMODE;
    if(op!=Q9D_READ || !b) return -Q9_ERR_UNKSVC;
    struct q9_raw_span *s=(void *)b;
    if(rng200_read((void *)(uintptr_t)0xfe104000,millis,s->bytes,s->count)) return -Q9_ERR_NOTRDY;
    return s->count;
}
