ENTRY(_start)
/* Keep the Multiboot module immediately following the loader above the legacy
 * 640 KiB memory hole. The kernel itself remains linked at 1 MiB. */
SECTIONS { . = 0x00200000; .text : { KEEP(*(.multiboot)) *(.text*) } .rodata : { *(.rodata*) } .data : { *(.data*) } .bss : { *(COMMON) *(.bss*) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }
