//-------------------------------------------------------------------------------------------------
// File:         q9x86_entry.S
//
// Description:  Multiboot entry of the Q9-OS x86 kernel: boot header, BSS clear, boot stack, jump
//               into C; GDT/TR load helper.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_sel.h"

#define MB_MAGIC   0x1BADB002          /* Multiboot 1 header magic */
#define MB_FLAGS   0x00000003          /* page-align modules, memory info */
#define BOOT_STACK_SIZE 16384

/* ---- Multiboot header: must lie in the first 8 KiB of the image -------- */
    .section .multiboot, "a"
    .balign 4
    .long MB_MAGIC
    .long MB_FLAGS
    .long -(MB_MAGIC + MB_FLAGS)

/* ---- Boot stack; later the stack of the system (idle) process ----------- */
    .section .bss
    .balign 16
Q9X_BootStackBottom:
    .skip BOOT_STACK_SIZE
    .globl Q9X_BootStackTop
Q9X_BootStackTop:

    .text

//-------------------------------------------------------------------------------------------------
// Function:     _start
// Description:  Kernel entry from a Multiboot loader (32-bit protected mode, flat
//               segments, paging off, interrupts off).
// Parameter:    EAX                              Multiboot magic 0x2BADB002
//               EBX                              address of the Multiboot information structure
// Return:       Never.
//-------------------------------------------------------------------------------------------------
    .globl _start
_start:
    cli
    cld
    /* Clear .bss; keep the boot magic in EDX meanwhile. */
    movl %eax, %edx
    movl $__bss_start, %edi
    movl $__bss_end, %ecx
    subl %edi, %ecx
    xorl %eax, %eax
    rep stosb

    movl $Q9X_BootStackTop, %esp
    xorl %ebp, %ebp
    pushl $0                            /* known EFLAGS state */
    popfl

    pushl %ebx                          /* arg 2: Multiboot info address */
    pushl %edx                          /* arg 1: Multiboot magic */
    call Q9X_KernelMain
halt:                                   /* Q9X_KernelMain never returns */
    cli
    hlt
    jmp halt

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_GdtLoad
// Description:  Load GDTR, reload CS via a far jump, reload the data segment
//               registers and load the task register.
// Parameter:    4(%esp)                          address of the 6-byte GDT pointer
//               8(%esp)                          TSS selector
// Return:       Nothing.
//-------------------------------------------------------------------------------------------------
    .globl Q9X_GdtLoad
Q9X_GdtLoad:
    movl 4(%esp), %eax
    lgdt (%eax)
    movw $Q9X_SEL_KDATA, %ax            /* system data selector */
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %gs
    movw %ax, %ss
    movw $Q9X_SEL_SYSGLOB, %ax          /* FS:[0] = system globals */
    movw %ax, %fs
    ljmp $Q9X_SEL_KCODE, $reload_cs     /* system code selector */
reload_cs:
    movl 8(%esp), %eax
    ltr %ax
    ret
