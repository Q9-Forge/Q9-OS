/* A blocking SVC must stop at its return PC, before the next instruction. */
#include "../../../../../lib/q9rt/native/programs/user.h"
int q9a_program(const char *parameters,const struct q9a_fork_params *startup)
{
    (void)parameters;(void)startup;
    __asm__ volatile("mov x0,#3\nmov x8,#54\nmov x9,#0x11\n"
        ".global q9_debug_test_svc\nq9_debug_test_svc:\nsvc #0\nmov x9,#0x55\n"
        :::"x0","x8","x9","memory","cc");
    return 7;
}
