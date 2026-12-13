#include "module_header.inc"
    Q9X_MODHDR 0x0d, 1, 0xa0, 0, 1, static_size, 16384
mod_name:
    .asciz FM_NAME
    .balign 4
mod_entry:
    pushl %esi
    pushl %edi
    call 1f
1:  popl %edx
    leal (mod_start-1b)(%edx), %esi
    movl %ebx, %edi
    movl (length-1b)(%edx), %ecx
    addl $(1b-mod_start), %ecx
    cld
    rep movsb
    // Reuse the copied header for the 68-byte file manager dispatch.
    movl $16, (%ebx)
    movl $16, %ecx
2:  movl (stub_offsets-1b-4)(%edx,%ecx,4), %eax
    addl %ebx, %eax
    movl %eax, (%ebx,%ecx,4)
    loop 2b
    popl %edi
    popl %esi
    xorl %eax,%eax
    ret
length: .long initialized_end-1b
#include "fm_dispatch.inc"
