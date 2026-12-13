/* Build a dispatch table in EBX using relative function offsets.
 * The driver supplies fn_offsets..fn_end, including any IRQ entry. */
#include "module_header.inc"
    Q9X_MODHDR 0x0e, 1, 0xa0, 0, 1, Q9_DRIVER_DATA, 1024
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
    movl $Q9_DISPATCH_MAGIC, (%ebx)
    leal (fn_offsets - mod_start)(%edx), %esi
    leal 4(%ebx), %edi
    movl $(fn_end - fn_offsets) / 4, %ecx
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
