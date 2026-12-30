#include "../handoff.h"
/* The EFI app copies this trampoline below 4 GiB. It owns the GDT and stack
 * before dropping paging and entering the shared 32-bit disk boot stage. */
.section .rdata,"dr"
.balign 8
.global q9_transition, q9_transition_end
q9_transition:
    cli
    cld
    leaq gdt(%rip),%rax
    subq $16,%rsp
    movw $23,(%rsp)
    movq %rax,2(%rsp)
    lgdt (%rsp)
    leaq compat(%rip),%rax
    pushq $8
    pushq %rax
    lretq
.code32
compat:
    movw $16,%ax
    movw %ax,%ds
    movw %ax,%es
    movw %ax,%ss
    movl $PC_EFI_STACK,%esp
    movl %cr4,%eax
    andl $~(1<<17),%eax
    movl %eax,%cr4
    movl %cr0,%eax
    andl $~(1<<31),%eax
    movl %eax,%cr0
    movl $0xc0000080,%ecx
    rdmsr
    andl $~(1<<8),%eax
    wrmsr
    movl %cr4,%eax
    andl $~((1<<12)|(1<<5)),%eax
    movl %eax,%cr4
    movl $PC_EFI_INFO,%ebx
    movl $0x200000,%eax
    jmpl *%eax
.balign 8
gdt:
    .quad 0,0x00cf9a000000ffff,0x00cf92000000ffff
q9_transition_end:
.code64

.balign 8
.global q9_disk_stage, q9_disk_stage_end, q9_bootfile, q9_bootfile_end
q9_disk_stage:
.incbin Q9_DISK_STAGE
q9_disk_stage_end:
q9_bootfile:
.incbin Q9_BOOTFILE
q9_bootfile_end:
