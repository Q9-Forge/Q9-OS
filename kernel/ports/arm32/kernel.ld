/* Keep the complete SD stream readable and immutable at 1 MiB.
 * Initialized globals have a private runtime copy below the boot stack. */
ENTRY(q9a_kernel_entry)
SECTIONS {
    . = 0x100000;
    .text : {
        KEEP(*(.module_header))
        KEEP(*(.rodata.kernelname))
        . = ALIGN(4);
        KEEP(*(.text.boot))
        *(.text .text.*)
        *(.rodata .rodata.*)
        . = ALIGN(8);
    }
    __data_load = .;
    .data 0x80000 : AT(__data_load) {
        __data_start = .;
        *(.data .data.*)
        . = ALIGN(4);
        __data_end = .;
        LONG(0)
    }
    .bss (NOLOAD) : {
        . = ALIGN(8);
        __bss_start = .;
        *(.bss*) *(COMMON)
        . = ALIGN(8);
        __bss_end = .;
    }
    __stack_top = 0x100000;
    /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .note* .comment*) }
    ASSERT(__bss_end + 0x10000 <= __stack_top, "kernel overlaps boot stack")
}
