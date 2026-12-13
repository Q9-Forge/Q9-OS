#include "q9x86_svcnum.h"
#include "module_header.inc"
#include "q9k_osglob.h"
    Q9X_MODHDR 0x0e, 1, 0xa0, 0, 2, static_size, 8192
mod_name:
    .asciz "scpc"
    .balign 4
mod_entry:
    // Keep the dispatch table at offset zero. Run the linked PIC image
    // immediately after it so the display globals stay per port.
    pushl %esi
    pushl %edi
    call 1f
1:  popl %edx
    leal (mod_start-1b)(%edx), %esi
    leal 32(%ebx), %edi
    movl (length-1b)(%edx), %ecx
    addl $(1b-mod_start), %ecx
    cld
    rep movsb
    popl %edi
    popl %esi
    movl $6, %ecx
2:  movl (functions-1b-4)(%edx,%ecx,4), %eax
    leal 32+(1b-mod_start)(%ebx,%eax), %eax
    movl %eax, (%ebx,%ecx,4)
    loop 2b
    movl $0x51395345, (%ebx)
    xorl %eax, %eax
    ret
.balign 4
length: .long initialized_end-1b
functions:
    .long pc_init-1b, pc_term-1b, pc_read-1b, pc_write-1b, pc_ready-1b, pc_getstat-1b

// Same system-state service gate as IOMan, for GP buffer allocation.
.globl pc_kcall
.hidden pc_kcall
pc_kcall:
    pushl %ebx
    movl 8(%esp), %eax
    movl %fs:0, %ebx
    call *Q9X_OG_SYSCALL(%ebx)
    popl %ebx
    ret
mod_end:
