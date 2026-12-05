ENTRY(_boot)
SECTIONS
{
    . = 0x40080000;
    .text : { KEEP(*(.text.boot)) *(.text .text.*) }
    .rodata : ALIGN(16) { *(.rodata .rodata.*) }
    .data : ALIGN(16) { *(.data .data.*) }
    .bss (NOLOAD) : ALIGN(16) { __boot_bss_start = .; *(.bss .bss.*) *(COMMON) . = ALIGN(16); __boot_bss_end = .; }
    .stack (NOLOAD) : ALIGN(16) { . += 0x10000; __boot_stack_top = .; }
    ASSERT(__boot_stack_top < 0x40200000, "boot loader overlaps kernel destination")
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
