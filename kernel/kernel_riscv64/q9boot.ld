OUTPUT_ARCH(riscv)
ENTRY(_start)
SECTIONS
{
    . = 0x80000000;
    __q9boot_start = .;
    .text : ALIGN(16) { KEEP(*(.text.boot)) *(.text .text.*) }
    .rodata : ALIGN(16) { *(.rodata .rodata.*) }
    .data : ALIGN(16) { *(.data .data.*) }
    .sdata : ALIGN(16) { __global_pointer$ = . + 0x800; *(.sdata .sdata.*) }
    .bss (NOLOAD) : ALIGN(16) {
        __bss_start = .; *(.bss .bss.*) *(COMMON); . = ALIGN(16); __bss_end = .;
    }
    __q9boot_end = __bss_end;
    /DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame .eh_frame.*) }
}
