/*
 * File:        q9x86_kernel.ld
 * Description: Linker script of the Q9-OS x86 kernel image (ELF32,
 *              loaded by a Multiboot loader at 1 MiB).
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 */

ENTRY(_start)

SECTIONS
{
    . = 0x00100000;
    __kernel_start = .;

    /* The Multiboot header must come first (within the first 8 KiB). */
    .text : {
        KEEP(*(.multiboot))
        *(.text .text.*)
    }

    .rodata : ALIGN(16) {
        *(.rodata .rodata.*)
    }

    .data : ALIGN(16) {
        *(.data .data.*)
    }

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
