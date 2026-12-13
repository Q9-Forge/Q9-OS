.section .multiboot,"a"
.align 4
.long 0x1BADB002
.long 3
.long -(0x1BADB002 + 3)
.section .bss
.align 16
.skip 8192
boot_stack_top:
.text
.globl _start
_start:
 cli
 cld
 movl $boot_stack_top, %esp
 pushl %ebx
 pushl %eax
 call q9boot_main
1: cli
 hlt
 jmp 1b
