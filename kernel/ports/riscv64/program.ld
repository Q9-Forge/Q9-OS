OUTPUT_ARCH(riscv)
ENTRY(q9a_program_entry)
SECTIONS
{
    . = 0x58;
    .image 0x58 : SUBALIGN(4) {
        KEEP(*(.text.start))
        *(.text .text.*)
        *(.rodata .rodata.*)
    }
    .data 0x10000000 : SUBALIGN(8) { *(.data .data.*) *(.sdata .sdata.*) *(.got .got.*) }
    __bss_start = .;
    .bss (NOLOAD) : { *(.bss .bss.*) *(.sbss .sbss.*) *(COMMON) }
    __bss_end = .;
    /DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame .eh_frame.*) }
}
