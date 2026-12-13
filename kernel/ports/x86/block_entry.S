/* The 32-bit loader hands the module its dispatch storage in EBX. */
#include "module_header.inc"
    Q9X_MODHDR 0x0e, 1, 0xa0, 0, Q9_BLOCK_EDITION, Q9_BLOCK_BYTES, Q9_BLOCK_STACK
mod_name:
    .asciz Q9X_MODULE_NAME
    .balign 4
mod_entry:
    pushl %ebx
    call q9_block_init
    addl $4, %esp
    ret
#ifdef Q9_BLOCK_KCALL
#include "q9k_osglob.h"
    .globl block_kcall
block_kcall:
    pushl %ebx
    movl 8(%esp), %eax
    movl %fs:0, %ebx
    call *Q9X_OG_SYSCALL(%ebx)
    popl %ebx
    ret
#endif
mod_end:
