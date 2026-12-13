/* SIMD literal/private loads plus state retained across debugger stops and SVC. */
#include "../../../../../lib/q9rt/native/programs/user.h"
typedef uint64_t pair __attribute__((vector_size(16)));
volatile pair q9_debug_vector={UINT64_C(0x1122334455667788),UINT64_C(0x8877665544332211)};
__attribute__((noinline)) pair q9_debug_literal(void)
{ return (pair){UINT64_C(0x1122334455667788),UINT64_C(0x8877665544332211)}; }
int q9a_program(const char *parameters,const struct q9a_fork_params *startup)
{
    (void)parameters;(void)startup;
    pair value=q9_debug_vector, expected=q9_debug_literal();
    __asm__ volatile(".global q9_debug_fp_stop\nq9_debug_fp_stop:\n"
        "nop\n" : "+w"(value), "+w"(expected));
    call(Q9A_SLEEP,3,0);
    return value[0]==expected[0] && value[1]==expected[1]?7:99;
}
