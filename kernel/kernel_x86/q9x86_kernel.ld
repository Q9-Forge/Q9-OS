/*
 * File:         q9x86_kernel.ld
 *
 * Description:  Linker script of the Q9-OS x86 kernel image (ELF32, loaded by a Multiboot loader
 *               at 1 MiB).
 * Owner:        cla / afoe
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

ENTRY(_start)

SECTIONS
{
    . = 0x00100000;
    __kernel_start = .;

    /* The Multiboot header must come first (within the first 8 KiB). */
    .text : {
        KEEP(*(.multiboot))
        KEEP(*(.q9kernel_module))
        *(.text .text.*)
    }

    .rodata : ALIGN(16) {
        *(.rodata .rodata.*)
    }

    .data : ALIGN(16) {
        *(.data .data.*)
    }
    /* The Q9 module trailer is a reserved zero byte and a CRC-24. Q9Boot and
     * ident expect this standard trailer before the kernel's out-of-module BSS. */
    .q9crc : ALIGN(1) {
        __kernel_crc = .;
        LONG(0)
    }
    __kernel_file_end = .;

    /* Zeroed by _start; also holds the boot stack. */
    .bss : ALIGN(16) {
        __bss_start = .;
        *(.bss .bss.*)
        *(COMMON)
        __bss_end = .;
    }

    __kernel_end = .;

    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}
