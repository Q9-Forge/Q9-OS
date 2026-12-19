ENTRY(_start)
SECTIONS {
    . = 0x200000;
    .text : { KEEP(*usb_entry.o(.text)) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss (NOLOAD) : { *(.bss*) *(COMMON) }
    ASSERT(. <= 0x210000, "BIOS loader exceeds 64 KiB")
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
