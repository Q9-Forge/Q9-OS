ENTRY(start)
SECTIONS {
    . = 0x100000;
    __loader = .;
    .loader : { KEEP(*(.multiboot)) *(.loader) *boot.o(.text* .rodata* .data*) }
    .tables (NOLOAD) : { *(.tables) *boot.o(.bss*) }
    __loader_end = ALIGN(4096);
    ASSERT(__loader_end <= 0x200000, "PC loader overlaps module pool")
    . = 0x200000;
    .user : { *(.user) }
    . = 0x400000;
    .kernel : {
        KEEP(*(.module_header))
        . = 0x400800;
        q9a_kernel_entry = .;
        BYTE(0xe9); LONG(q9a_main - q9a_kernel_entry - 5);
        *(.text*) *(.rodata*) *(.data*)
        . = ALIGN(16); LONG(0);
    }
    __bss_start = .;
    .bss (NOLOAD) : { *(.bss*) *(COMMON) . = ALIGN(16); __bss_end = .; __data_end = .; . += 65536; __stack_top = .; }
    /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) }
}
