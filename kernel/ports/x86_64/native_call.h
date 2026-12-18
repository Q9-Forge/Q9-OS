#pragma once
#include <stdint.h>
struct q9_native_result { int64_t value; uint64_t extra, remaining; };

static inline struct q9_native_result q9_native_call(unsigned service, uint64_t a,
                                                     uint64_t b, uint64_t c, uint64_t d)
{
    /* The common I/O retry path rewinds exactly four bytes. */
    __asm__ volatile("nop; nop; int $0x80"
                     : "+D"(a), "+S"(b), "+d"(c), "+c"(d)
                     : "a"(service) : "memory", "cc");
    return (struct q9_native_result){(int64_t)a,b,c};
}

/* The shared process loader seeds x[28] with the private data base. */
#define Q9_NATIVE_DATA_BASE q9_native_data_base
static inline void *q9_native_data_base(void)
{
    void *base;
    __asm__ volatile("mov %%gs:0,%0":"=r"(base));
    return base;
}
