#include "execution_profile.h"
.section .text.start,"ax"
.global q9a_program_entry
q9a_program_entry:
    .byte 0xeb,0x16,0x90,0x90
    .long 0
    .quad Q9A_PROFILE_MAGIC,Q9A_EXECUTION_ABI
    mov %rdi,%rsi
    mov 24(%rsi),%rdi
    and $-16,%rsp
    call q9a_program
    mov %eax,%edi
    mov $17,%eax
    int $0x80
    ud2

.balign 4
.global q9a_signal_return
.hidden q9a_signal_return
q9a_signal_return:
    xor %edi,%edi
    mov $47,%eax
    int $0x80
    ud2
