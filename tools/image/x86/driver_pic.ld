/* A private PIC image followed by zeroed driver state. Reserve 32
 * bytes for the SCF dispatch table when the driver exposes one. */
ENTRY(mod_start)
SECTIONS {
    . = 0;
    .text : {
        *(.text .text.*) *(.rodata .rodata.*) *(.data .data.*)
        . = ALIGN(16);
        initialized_end = .;
    }
    .bss (NOLOAD) : { *(.bss .bss.* COMMON) }
    static_size = ABSOLUTE(. + 32);
    /DISCARD/ : { *(.comment) *(.note.*) *(.eh_frame*) }
}
