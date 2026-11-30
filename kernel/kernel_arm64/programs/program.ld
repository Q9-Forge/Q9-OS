ENTRY(q9a_program_entry)
SECTIONS
{
    . = 0x58;
    .image 0x58 : SUBALIGN(4) {
        KEEP(*(.text.start))
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.data .data.*)
        BYTE(0); . = ALIGN(. + 4, 16) - 4;
        __module_crc = .; LONG(0);
    }
    __bss_start = .;
    .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) . = ALIGN(16); }
    __bss_end = .;
    .forbidden : { *(.got*) }
    ASSERT(SIZEOF(.forbidden) == 0, "ARM64 PIC modules cannot use the GOT")
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
