// Position-independent SCF character driver. EBX points to driver statics.
#include "q9x86_svcnum.h"
#include "modmac.inc"
    Q9X_MODHDR 0x0e, 1, 0xa0, 0, 1, 64, 1024
mod_name:
    .asciz "scpc"
    .balign 4
mod_entry:
    call 1f
1:  popl %edx
    movl $0x51395344, (%ebx)  // Q9_SCFDRV_MAGIC
    movl $5, %ecx
2:  movl (functions-1b-4)(%edx,%ecx,4), %eax
    addl %edx, %eax
    movl %eax, (%ebx,%ecx,4)
    loop 2b
    xorl %eax, %eax
    ret
.balign 4
functions:
    .long pc_init-1b, pc_term-1b, pc_read-1b, pc_write-1b, pc_ready-1b
mod_end: // Final size, parity and CRC are set by q9x86_modfix after linking.
