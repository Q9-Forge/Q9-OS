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
    /* Allocator region: 16 MiB of RAM above the 2 MiB kernel window. Both ends are
       2 MiB aligned so the identity map can grant it with whole blocks. */
    __q9a_heap_start = 0x40400000;
    __q9a_heap_end = __q9a_heap_start + 0x1000000;
    ASSERT(__stack_top <= __q9a_heap_start, "kernel overlaps the allocator region")
}
