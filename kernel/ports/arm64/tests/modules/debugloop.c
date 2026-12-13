/* Deterministic instructions and private state for the real debugger test. */
#include "../../../../../lib/q9rt/native/programs/user.h"
volatile uint64_t q9_debug_marker=7;
int q9a_program(const char *parameters,const struct q9a_fork_params *startup)
{
    (void)startup;
    if(equal(parameters,"wait")) {
        struct result child=fork_program_paths("sleep","50",0);
        if(child.value<0 || call(Q9A_WAIT,(uint64_t)child.value,0).value!=child.value) return 99;
        return (int)q9_debug_marker;
    }
    __asm__ volatile(
        ".global q9_debug_test_start\nq9_debug_test_start:\n"
        "mov x9,#0\nmov x10,#3\n"
        ".global q9_debug_test_loop\nq9_debug_test_loop:\n"
        "add x9,x9,#1\nsubs x10,x10,#1\nb.ne q9_debug_test_loop\n"
        :::"x9","x10","cc");
    return (int)q9_debug_marker;
}
