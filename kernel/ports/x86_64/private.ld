ENTRY(q9a_program_entry)
SECTIONS {
    .image 0x58 : SUBALIGN(8) {
        KEEP(*(.text.start))
        *(.text .text.*)
        *(.rodata .rodata.*)
        . = ALIGN(16);
    }
    .data : {
        /* GS:0 points to the command runtime state following this slot. */
        QUAD(ADDR(.data) + 8); . += 4088 + __scratch;
        *(.data .data.*)
        . = ALIGN(16);
    }
    .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) }
    __bss_end = .;
    /DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame .eh_frame.*) }
}
