#include "../kernel_common/native/execution_profile.h"

.section .text.start,"ax"
.balign 4
.globl q9a_program_entry
q9a_program_entry:
    j q9a_native_entry
    .word 0
    .quad Q9A_PROFILE_MAGIC
    .quad Q9A_EXECUTION_ABI

.section .text,"ax"
.balign 4
q9a_native_entry:
    mv a1, a0
    ld a0, 24(a1)
    call q9a_program
    li a7, 17
    ecall
1:  j 1b

.globl q9a_signal_return
.hidden q9a_signal_return
q9a_signal_return:
    li a0, 0
    li a7, 47
    ecall
    ebreak
