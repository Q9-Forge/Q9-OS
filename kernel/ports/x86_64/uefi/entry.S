#include "../handoff.h"
/* The EFI app copies this trampoline to PC_EFI_TRAMPOLINE. */
.section .rdata,"dr"
.balign 8
#ifdef __i386__
#define q9_transition _q9_transition
#define q9_transition_end _q9_transition_end
#define q9_disk_stage _q9_disk_stage
#define q9_disk_stage_end _q9_disk_stage_end
#define q9_bootfile _q9_bootfile
#define q9_bootfile_end _q9_bootfile_end
#endif
.global q9_transition, q9_transition_end
q9_transition:
    cli
    cld
#ifdef __i386__
    lgdt PC_EFI_TRAMPOLINE+(gdt_pointer-q9_transition)
    ljmp $8,$PC_EFI_TRAMPOLINE+(compat-q9_transition)
#else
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
#endif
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
#ifdef __i386__
gdt_pointer:
    .short 23
    .long PC_EFI_TRAMPOLINE+(gdt-q9_transition)
#endif
q9_transition_end:
#ifndef __i386__
.code64
#endif

.balign 8
.global q9_disk_stage, q9_disk_stage_end, q9_bootfile, q9_bootfile_end
q9_disk_stage:
.incbin Q9_DISK_STAGE
q9_disk_stage_end:
q9_bootfile:
.incbin Q9_BOOTFILE
q9_bootfile_end:
#ifdef __i386__
.global _q9_bootstrap, _q9_bootstrap_end
_q9_bootstrap:
.incbin Q9_BOOTSTRAP
_q9_bootstrap_end:
#endif
