#include "modmac.inc"
    Q9X_MODHDR 0x0d, 1, 0xa0, 0, 1, static_size, 16384
mod_name:
    .asciz "fatfm"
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
fm_common:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    pushl 8(%ebp)                       /* arg 4: Q9_PathCom * or Q9_DevList * */
    pushl %eax                          /* arg 3: parameter block */
    pushl %ecx                          /* arg 2: Q9_FM_* index */
    pushl %ebx                          /* arg 1: FATFM * */
    call fat_dispatch
    addl $16, %esp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

.macro FM_STUB idx
fm_stub_\idx:
    movl $\idx, %ecx
    jmp fm_common
.endm

    FM_STUB 0
    FM_STUB 1
    FM_STUB 2
    FM_STUB 3
    FM_STUB 4
    FM_STUB 5
    FM_STUB 6
    FM_STUB 7
    FM_STUB 8
    FM_STUB 9
    FM_STUB 10
    FM_STUB 11
    FM_STUB 12
    FM_STUB 13
    FM_STUB 14
    FM_STUB 15

    .balign 4
stub_offsets:
    .long fm_stub_0  - mod_start
    .long fm_stub_1  - mod_start
    .long fm_stub_2  - mod_start
    .long fm_stub_3  - mod_start
    .long fm_stub_4  - mod_start
    .long fm_stub_5  - mod_start
    .long fm_stub_6  - mod_start
    .long fm_stub_7  - mod_start
    .long fm_stub_8  - mod_start
    .long fm_stub_9  - mod_start
    .long fm_stub_10 - mod_start
    .long fm_stub_11 - mod_start
    .long fm_stub_12 - mod_start
    .long fm_stub_13 - mod_start
    .long fm_stub_14 - mod_start
    .long fm_stub_15 - mod_start

    .globl fat_initcall
    .hidden fat_initcall
fat_initcall:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %ecx
    pushl %edx
    pushl %esi
    pushl %edi
    movl 12(%ebp), %ebx
    call *8(%ebp)
    leal -20(%ebp), %esp
    popl %edi
    popl %esi
    popl %edx
    popl %ecx
    popl %ebx
    popl %ebp
    ret
mod_end:
