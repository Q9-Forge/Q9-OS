/* Programs with mutable C globals execute from their own process allocation. */
ENTRY(mod_start)
SECTIONS {
    . = 0;
    .text : {
        KEEP(*(.text.q9head))
        *(.text .text.*) *(.rodata .rodata.*) *(.data .data.*)
        . = ALIGN(16);
    }
    .bss (NOLOAD) : { *(.bss .bss.* COMMON) }
    process_bytes = ABSOLUTE(. + 512);
    /DISCARD/ : { *(.comment) *(.note.*) *(.eh_frame*) }
}
