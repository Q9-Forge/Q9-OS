/* Install the service table in private state. Code runs in place. */
#include FM_HEADER
#include "module_header.inc"
    Q9X_MODHDR 0x0d, 1, 0xa0, 0, 1, FM_STATE, FM_STACK, flat=1
mod_name:
    .asciz Q9X_MODULE_NAME
    .balign 4
mod_entry:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    call 1f
1:
    popl %edx
    subl $(1b - mod_start), %edx
    movl $16, (%ebx)                    /* dispatch.count = Q9_FM_COUNT */
    leal (stub_offsets - mod_start)(%edx), %esi
    leal 4(%ebx), %edi
    movl $16, %ecx
2:
    movl (%esi), %eax
    addl %edx, %eax
    movl %eax, (%edi)
    addl $4, %esi
    addl $4, %edi
    decl %ecx
    jnz 2b
    xorl %eax, %eax
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret
#include "fm_dispatch.inc"
