//-------------------------------------------------------------------------------------------------
// File:         q9x86_entry.S
//
// Description:  Multiboot entry of the Q9-OS x86 kernel: boot header, BSS clear, boot stack, jump
//               into C; GDT/TR load helper.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Comments: error names instead of numbers, named offsets, wording         | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9k_sel.h"

#define MB_HEADER_SIG   0x1BADB002          /* Multiboot 1 header signature */
#define MB_FLAGS   0x00000003          /* page-align modules, memory info */
#define BOOT_STACK_SIZE 16384

/* ---- Multiboot header: must lie in the first 8 KiB of the image -------- */
    .section .multiboot, "a"
    .balign 4
    .long MB_HEADER_SIG
    .long MB_FLAGS
    .long -(MB_HEADER_SIG + MB_FLAGS)

/* The Multiboot image also carries a Q9 system-module header for its kernel
 * image. Multiboot needs its header at byte zero; this header follows it and
 * describes the live kernel image through __kernel_end. */
    .section .q9kernel_module, "a"
    .balign 2
    .globl Q9X_KernelModule
Q9X_KernelModule:
    .short 0x4AFC
    .short 0x0002
    .long __kernel_file_end - Q9X_KernelModule
    .long 0
    .long Q9X_KernelModuleName - Q9X_KernelModule
    .short 0x0555
    .short 0x0C01
    .short 0xA000
    .short 1
    .long 0, 0, 0
    .long Q9X_Q9BootEntry - Q9X_KernelModule
    .long 0, 0, 0, 0, 0, 0, 0
    .zero 18
    .short 0                         /* patched after link with module parity */
Q9X_KernelModuleName:
    .asciz "kernel"

/* ---- Boot stack; later the stack of the system (idle) process ----------- */
    .section .bss
    .balign 16
Q9X_BootStackBottom:
    .skip BOOT_STACK_SIZE
// Q9X_BootStackTop: top of the boot stack (the stack grows down from here); later the
// stack of the system process. Data label, no code.
    .globl Q9X_BootStackTop
Q9X_BootStackTop:

    .text

//-------------------------------------------------------------------------------------------------
// Function:     _start
// Description:  Kernel entry from a Multiboot loader (32-bit protected mode, flat
//               segments, paging off, interrupts off).
// Parameter:    EAX                              Multiboot loader signature 0x2BADB002
//               EBX                              address of the Multiboot information structure
// Return:       Never.
//-------------------------------------------------------------------------------------------------
#ifndef Q9X_Q9BOOT_ONLY
    .globl _start
_start:
    cli
    cld
    /* Clear .bss; keep the loader signature in EDX meanwhile. */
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
    pushl %edx                          /* arg 1: Multiboot loader signature */
    call Q9X_LoaderPrepare
    addl $8,%esp
    testl %eax,%eax
    jz halt
    pushl %eax
    pushl $0x51394231
    call Q9X_KernelMain
halt:                                   /* Q9X_KernelMain never returns */
    cli
    hlt
    jmp halt
#endif

/* Native Q9Boot module entry. The loader has copied this module to its linked
 * address and passes the validated boot handoff as the sole argument. */
    .globl Q9X_Q9BootEntry
Q9X_Q9BootEntry:
    cli
    cld
    movl 4(%esp), %edx
    movl $__bss_start, %edi
    movl $__bss_end, %ecx
    subl %edi, %ecx
    xorl %eax, %eax
    rep stosb
    movl $Q9X_BootStackTop, %esp
    xorl %ebp, %ebp
    pushl %edx
    pushl $0x51394231
    call Q9X_KernelMain
q9boot_halt:
    cli
    hlt
    jmp q9boot_halt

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
