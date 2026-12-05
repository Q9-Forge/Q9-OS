/* One page-relocatable ARM64 image for every board. */
ENTRY(_start)
SECTIONS
{
    . = 0;
    .module_header : { KEEP(*(.module_header)) }
    . = 0x800;
    .text : { KEEP(*(.text.boot)) *(.text .text.*) }
    ASSERT(_start == 0x800, "fixed raw-boot entry moved")
    .rodata : ALIGN(16) { *(.rodata .rodata.*) }
    __data_load = ALIGN(., 16);
    .data 0x200000 : AT(__data_load) {
        __data_start = .; *(.data .data.*) . = ALIGN(8);
        __got_start = .; *(.got) __got_end = .; BYTE(0); . = ALIGN(16); __data_end = .;
    }
    .image_crc (__data_load + SIZEOF(.data)) : AT(__data_load + SIZEOF(.data)) {
        . = ALIGN(. + 4, 4096) - 4; __module_crc = .; LONG(0);
    }
    __image_end = .;
    .bss __image_end (NOLOAD) : AT(__image_end) {
        __bss_start = .; *(.bss .bss.*) *(COMMON) . = ALIGN(16);
    }
    ASSERT(ADDR(.bss) + SIZEOF(.bss) <= 0x200000, "kernel BSS overlaps initialized state")
    __bss_end = __data_end;
    .stack __data_end (NOLOAD) : AT(__data_end) { . += 0x10000; __stack_top = .; }
    ASSERT(__stack_top < 0x600000, "kernel exceeds reserved bootstrap window")
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
