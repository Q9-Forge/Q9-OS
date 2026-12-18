#pragma once
#include <cpuid.h>

static inline int pc_rng_available(void)
{
    unsigned a,b,c,d;
    return __get_cpuid(1,&a,&b,&c,&d) && (c&(1U<<30));
}

static inline int pc_rng_word(unsigned *word)
{
    for(unsigned i=0;i<10;i++) {
        unsigned value;
        unsigned char valid;
        __asm__ volatile("rdrand %0; setc %1":"=r"(value),"=qm"(valid)::"cc");
        if(valid) {
            *word=value;
            return 1;
        }
    }
    return 0;
}
