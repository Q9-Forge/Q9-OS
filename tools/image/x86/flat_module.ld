ENTRY(mod_start)
SECTIONS {
    . = 0;
    .text : { *(.text.q9head) *(.text .text.*) *(.rodata .rodata.*) }
    /DISCARD/ : { *(.comment) *(.note.*) *(.eh_frame*) }
}
