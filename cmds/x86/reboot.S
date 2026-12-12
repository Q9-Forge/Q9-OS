// x86 supervisor program. Reset the PC through the chipset, falling
// back to the keyboard controller if the reset control port is absent.
#include "q9x86_svcnum.h"
#include "modmac.inc"
#include "../../include/q9errno.h"

    Q9X_MODHDR 1, 1, 0xa0, 0, 1, 0, 4096
mod_name:
    .asciz "reboot"
    .balign 4
mod_entry:
    // q9sh supplies a NUL-terminated parameter string. Reject arguments.
    testl %eax, %eax
    jz denied
    cmpl $0, Q9X_FP_OWNER(%eax)
    jne denied
    cmpl $0, Q9X_FP_PARSIZE(%eax)
    je reset
    movl Q9X_FP_PARAMS(%eax), %edx
    testl %edx, %edx
    jz bad_args
    cmpb $0, (%edx)
    jne bad_args
reset:
    pushfl
    cli
    movw $0xcf9, %dx
    movb $2, %al
    outb %al, %dx
    movb $6, %al
    outb %al, %dx
    movl $65536, %ecx
1:  inb $0x64, %al
    testb $2, %al
    jz 2f
    loop 1b
    jmp failed
2:  movb $0xfe, %al
    outb %al, $0x64
failed:
    popfl
    Q9X_EXIT $Q9_ERR_UNKSVC
bad_args:
    Q9X_EXIT $Q9_ERR_PARAM
denied:
    Q9X_EXIT $Q9_ERR_PERMIT
mod_end:
