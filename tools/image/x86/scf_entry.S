/* Call the shared SCF driver initializer with the module statics. */
#include "module_header.inc"
    Q9X_MODHDR 0x0e, 1, 0xa0, 0, 1, 64, 1024, flat=1
mod_name:
    .asciz Q9X_MODULE_NAME
    .balign 4
mod_entry:
    pushl %ebx
    call SCF_INIT
    popl %ebx
    ret
#ifdef Q9_PKDVR
#include "q9k_osglob.h"
    .globl pk_call
    .hidden pk_call
pk_call:
    pushl %ebx
    movl 8(%esp), %eax
    movl %fs:0, %ebx
    call *Q9X_OG_SYSCALL(%ebx)
    popl %ebx
    ret
#endif
