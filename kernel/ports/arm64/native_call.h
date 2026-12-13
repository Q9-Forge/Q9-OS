/* Register binding for the native Q9 process ABI. */
#pragma once
#include <stdint.h>
struct q9_native_result { int64_t value; uint64_t extra, remaining; };

static inline struct q9_native_result q9_native_call(unsigned service, uint64_t a,
                                                     uint64_t b, uint64_t c, uint64_t d)
{
    register uint64_t r0 __asm__("x0") = a;
    register uint64_t r1 __asm__("x1") = b;
    register uint64_t r2 __asm__("x2") = c;
    register uint64_t r3 __asm__("x3") = d;
    register uint64_t code __asm__("x8") = service;
    __asm__ volatile("svc #0" : "+r"(r0), "+r"(r1), "+r"(r2), "+r"(r3)
                     : "r"(code) : "memory", "cc");
    return (struct q9_native_result){(int64_t)r0,r1,r2};
}
