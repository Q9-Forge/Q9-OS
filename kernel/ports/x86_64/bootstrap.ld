ENTRY(start)
SECTIONS {
    . = 0x100000;
    __loader = .;
    .loader : { KEEP(*(.multiboot)) *(.loader) *boot.o(.text* .rodata* .data*) }
    .tables (NOLOAD) : { *(.tables) *boot.o(.bss*) }
    __loader_end = ALIGN(4096);
    ASSERT(__loader_end <= 0x1ff000, "PC loader overlaps framebuffer handoff page")
    . = 0x200000;
    .user : { *(.user) }
    . = 0x400000;
    .kernel : {
        KEEP(*(.module_header))
        . = 0x400800;
        q9a_kernel_entry = .;
        BYTE(0xe9); LONG(q9a_main - q9a_kernel_entry - 5);
        /* Q9L1 follows the entry jump. Packaging fills the copy before sealing. */
        . = ALIGN(8);
        LONG(0x314c3951); LONG(SIZEOF(.loader));
        __pc_loader_image = .;
        . += SIZEOF(.loader);
        *(.text*) *(.rodata*) *(.data.rel.ro .data.rel.ro.*)
        __kernel_writable_data = .;
        *(.data .data.* .sdata .sdata.*)
        ASSERT(. == __kernel_writable_data, "mutable initialized data in sealed kernel")
        . = ALIGN(16); LONG(0);
    }
    ASSERT(start == 0x100010 && __pc_loader_image == 0x400810, "Q9L1 layout changed")
    __bss_start = .;
    .bss (NOLOAD) : { *(.bss*) *(COMMON) . = ALIGN(16); __bss_end = .; __data_end = .; . += 65536; __stack_top = .; }
    /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) }
}
