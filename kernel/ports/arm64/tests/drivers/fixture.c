#include "../../../../../include/q9driver.h"
static uint64_t counter=7;
static uint64_t * volatile pointer=&counter;
static uint64_t increment(uint64_t n) { return n+1; }
static uint64_t (* volatile function)(uint64_t)=increment;
int64_t q9a_driver_dispatch(void *data,uint64_t op,uintptr_t a,uintptr_t b)
{
    (void)data;
    switch(op) {
    case Q9D_START: counter=a;return 0;
    case Q9D_READ:return (int64_t)(*pointer+function(b));
    case Q9D_WRITE:counter+=a;return (int64_t)counter;
    case Q9D_POLL: {
        int64_t other=q9a_driver_call((const struct q9a_driver_instance *)a,Q9D_WRITE,b,0);
        return (int64_t)counter+other;
    }
    default:return -1;
    }
}
