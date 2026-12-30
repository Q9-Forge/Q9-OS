#include "handoff.h"
/* Multiboot v1 supplies a flat 32-bit entry and the firmware map in EBX. */
.section .multiboot,"a"
.balign 4
.long 0x1badb002, 3, -(0x1badb002+3), PC_EFI_SHIM_MAGIC

.section .loader,"ax"
.code32
.global start
start:
    cli
    cld
    cmpl $0x2badb002,%eax
    jne stop
    movl %ebx,%edi
    movl $0x80000000,%eax
    cpuid
    cmpl $0x80000001,%eax
    jb stop
    movl $0x80000001,%eax
    cpuid
    btl $29,%edx
    jnc stop

    /* 64 GiB identity map with 2 MiB leaves. Tables are zeroed ELF BSS. */
    movl $(pdpt+7),pml4
    xorl %ecx,%ecx
    movl $(dirs+7),%eax
1:  movl %eax,pdpt(,%ecx,8)
    addl $4096,%eax
    incl %ecx
    cmpl $64,%ecx
    jb 1b
    xorl %ecx,%ecx
    movl $0x83,%eax
    xorl %edx,%edx
2:  movl %eax,dirs(,%ecx,8)
    movl %edx,dirs+4(,%ecx,8)
    addl $0x200000,%eax
    adcl $0,%edx
    incl %ecx
    cmpl $32768,%ecx
    jb 2b
    lgdt gdt_pointer
    movl %cr4,%eax
    orl $0x20,%eax
    movl %eax,%cr4
    movl $pml4,%eax
    movl %eax,%cr3
    movl $0xc0000080,%ecx
    rdmsr
    orl $0x100,%eax
    wrmsr
    movl %cr0,%eax
    orl $0x80010000,%eax
    movl %eax,%cr0
    ljmp $8,$long_entry
stop:
    movb $2,%al
    outb %al,$0xf4
    hlt
    jmp stop
.balign 8
gdt:
    .quad 0,0x00af9a000000ffff,0x00cf92000000ffff
    .quad 0x00cff2000000ffff,0x00affa000000ffff
.global tss_descriptor
tss_descriptor: .quad 0,0
gdt_pointer:
    .short 55
    .long gdt
.code64
long_entry:
    movw $16,%ax
    movw %ax,%ds
    movw %ax,%es
    movw %ax,%ss
    leaq __stack_top(%rip),%rsp
    movl %edi,%edi
    call pc_boot
    ud2
.section .tables,"aw",@nobits
.balign 4096
pml4: .skip 4096
pdpt: .skip 4096
.global dirs
dirs: .skip 64*4096
