ENTRY(mod_entry)
SECTIONS {
    .text 0 : {
        . = 88;
        KEEP(*(.text.entry))
        *(.text .text.* .rodata .rodata.*)
        . = ALIGN(8);
    }
    ASSERT(mod_entry == 88, "entry must follow module header")
    .data 0x10000000 : {
        . += DEFINED(state_size) ? state_size : 0;
        __pic_base = .;
        *(.got.plt)
        __got_begin = .;
        *(.got)
        __got_end = .;
        *(.data .data.*)
        . = ALIGN(8);
    }
    .bss (NOLOAD) : { *(.bss .bss.* COMMON) . = ALIGN(8); }
    /DISCARD/ : { *(.comment .note.* .ARM.attributes .ARM.exidx* .ARM.extab*) }
}
