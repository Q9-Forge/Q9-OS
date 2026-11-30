ENTRY(q9a_program_entry)
SECTIONS
{
    .image 0x58 : SUBALIGN(4) {
        KEEP(*(.text.start))
        *(.text .text.*)
        *(.rodata .rodata.*)
        . = ALIGN(16);
    }
    .data 0x10000000 : {
        __data_start = .;
        *(.data .data.*)
        . = ALIGN(16);
    }
    .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) . = ALIGN(16); }
    __data_end = .;
    .forbidden : { *(.got*) }
    ASSERT(SIZEOF(.forbidden) == 0, "ARM64 shared modules cannot use the GOT")
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
