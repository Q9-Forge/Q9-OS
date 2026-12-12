// BIOS USB boot reserves a contiguous RAM disk below the Q9Boot stream.
// Only the loader supplies its physical base and sector count at build time.
#include "q9x86_svcnum.h"
#include "modmac.inc"

    Q9X_MODHDR 0x0e, 1, 0xa0, 0, 1, 64, 1024
mod_name:
    .asciz "rbram"
    .balign 4
mod_entry:
    call 1f
1:  popl %edx
    movl $0x51395244, (%ebx)    // Q9_RBFDRV_MAGIC
    leal (ok-1b)(%edx), %eax
    movl %eax, 4(%ebx)          // init
    movl %eax, 8(%ebx)          // term
    leal (read_sec-1b)(%edx), %eax
    movl %eax, 12(%ebx)
    leal (write_sec-1b)(%edx), %eax
    movl %eax, 16(%ebx)
ok:
    xorl %eax, %eax
    ret

// cdecl (globals, device, lba, buffer), one 512-byte RBF sector.
read_sec:
    movl $0xf4, %eax
    jmp transfer
write_sec:
    movl $0xf5, %eax
transfer:
    movl 12(%esp), %edx
    cmpl $RAM_SECTORS, %edx
    jae invalid
    pushl %esi
    pushl %edi
    shll $9, %edx
    leal RAM_BASE(%edx), %esi
    movl 24(%esp), %edi
    cmpl $0xf4, %eax
    je copy
    xchgl %esi, %edi
copy:
    cld
    movl $128, %ecx
    rep movsl
    popl %edi
    popl %esi
    xorl %eax, %eax
invalid:
    ret
mod_end:
