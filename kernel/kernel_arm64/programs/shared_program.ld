ENTRY(q9a_program_entry)
SECTIONS
{
    /* The native entry follows the 88-byte header. Keep subsequent input
       sections' natural alignment, including 64-bit constant-pool loads. */
    .image 0x58 : { KEEP(*(.text.start)) }
    .code ALIGN(16) : {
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
