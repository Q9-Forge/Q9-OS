ENTRY(_start)
SECTIONS
{
    /* QEMU virt RAM begins at 0x40000000; leave room for its device tree. */
    . = 0x40200000;
    .module_header : { KEEP(*(.module_header)) }
    .text : { KEEP(*(.text.boot)) *(.text .text.*) }
    .rodata : ALIGN(16) { *(.rodata .rodata.*) }
    .data : ALIGN(16) { *(.data .data.*) BYTE(0); . = ALIGN(. + 4, 16) - 4;
        __module_crc = .; LONG(0); }
    .bss (NOLOAD) : ALIGN(16) {
        __bss_start = .;
        *(.bss .bss.*) *(COMMON)
        . = ALIGN(16);
        __bss_end = .;
    }
    .stack (NOLOAD) : ALIGN(16) {
        . += 0x10000;
        __stack_top = .;
    }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
