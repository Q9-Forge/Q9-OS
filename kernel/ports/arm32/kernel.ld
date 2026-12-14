ENTRY(_start)
PHDRS { code PT_LOAD FLAGS(5); ram PT_LOAD FLAGS(6); }
SECTIONS {
    . = 0x8000;
    .text : { KEEP(*(.text.boot)) *(.text*) } :code
    .rodata : { *(.rodata*) }
    .data : { *(.data*) } :ram
    .bss (NOLOAD) : {
        . = ALIGN(8);
        __bss_start = .;
        *(.bss*) *(COMMON)
        . = ALIGN(8);
        __bss_end = .;
    } :ram
    __stack_top = 0x100000;
    ASSERT(__bss_end + 0x10000 <= __stack_top, "kernel overlaps boot stack")
}
