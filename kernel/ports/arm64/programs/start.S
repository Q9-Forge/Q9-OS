#include "../../../native/execution_profile.h"
.section .text.start, "ax"
.global q9a_program_entry
q9a_program_entry:
    b q9a_native_entry
    .long 0
    .quad Q9A_PROFILE_MAGIC
    .quad Q9A_EXECUTION_ABI
q9a_native_entry:
    mov x1, x0                 /* native fork_params startup record */
    ldr x0, [x1, #24]           /* C entry: parameter bytes, startup record */
    bl q9a_program
    mov x8, #17
    svc #0
1:  b 1b

/* Intercept handlers return through F$RTE; the saved frame stays in EL1. */
.global q9a_signal_return
.hidden q9a_signal_return
q9a_signal_return:
    mov x0, #0
    mov x8, #47
    svc #0
    brk #0
