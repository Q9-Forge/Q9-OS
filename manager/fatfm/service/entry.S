#define FM_NAME "fatfm"
#define FM_DISPATCH fat_dispatch
#include "fm_pic.inc"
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
