OUTPUT_ARCH(riscv)
ENTRY(q9a_program_entry)
SECTIONS
{
    . = 0x58;
    .image 0x58 : SUBALIGN(4) {
        KEEP(*(.text.start))
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.data .data.*) *(.sdata .sdata.*)
        *(.got .got.*)
        BYTE(0); . = ALIGN(. + 4, 16) - 4; LONG(0);
    }
    __bss_start = .;
    .bss (NOLOAD) : { *(.bss .bss.*) *(.sbss .sbss.*) *(COMMON) }
    __bss_end = .;
    /DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame .eh_frame.*) }
}
