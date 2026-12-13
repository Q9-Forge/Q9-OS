// Service-block driver entry: convert EBX to a C argument.
#include "q9x86_svcnum.h"
#include "modmac.inc"
    Q9X_MODHDR 0x0e, 1, 0xa0, 0, 1, 256, 2048
mod_name:
    .asciz "rbahci"
    .balign 4
mod_entry:
    pushl %ebx
    call q9_ahci_init
    addl $4, %esp
    ret
#include "q9k_osglob.h"
    .globl ahci_kcall
ahci_kcall:
    pushl %ebx
    movl 8(%esp), %eax
    movl %fs:0, %ebx
    call *Q9X_OG_SYSCALL(%ebx)
    popl %ebx
    ret
mod_end:
