/* Fixed-address RV64 kernel module for QEMU virt. The loader copies the first
   Q9Boot module here before calling its entry; the rest of the kernel C is the
   same shared 64-bit runtime compiled by build.sh. */
OUTPUT_ARCH(riscv)
ENTRY(q9a_kernel_entry)
KERNEL_BASE = 0x80300000;
SECTIONS
{
    . = KERNEL_BASE;
    .module_header : { KEEP(*(.module_header)) }
    . = KERNEL_BASE + 0x800;
    .text : { KEEP(*(.text.kernel_entry)) *(.text.trap) *(.text .text.*) }
    ASSERT(q9a_kernel_entry == KERNEL_BASE + 0x800, "Q9 kernel module entry moved")
    .rodata : ALIGN(16) { *(.rodata .rodata.*) }
    __data_load = ALIGN(LOADADDR(.rodata) + SIZEOF(.rodata), 16);
    .data KERNEL_BASE + 0x200000 : AT(__data_load) {
        __data_start = .;
        PROVIDE(__global_pointer$ = . + 0x800);
        *(.data .data.*) *(.sdata .sdata.*)
        . = ALIGN(8);
        __got_start = .; *(.got .got.*); __got_end = .;
        BYTE(0); . = ALIGN(16); __data_end = .;
    }
    .module_crc ALIGN(__data_load + SIZEOF(.data), 4096) - 4 :
        AT(ALIGN(__data_load + SIZEOF(.data), 4096) - 4) {
        __module_crc = .; LONG(0);
    }
    __module_file_end = LOADADDR(.module_crc) + SIZEOF(.module_crc);
    __image_end = ADDR(.module_crc) + SIZEOF(.module_crc);
    .bss __image_end (NOLOAD) : AT(__module_file_end) {
        __bss_start = .; *(.bss .bss.*) *(COMMON); . = ALIGN(16); __bss_end = .;
    }
    ASSERT(__bss_end <= KERNEL_BASE + 0x200000, "RV64 kernel BSS overlaps initialized state")
    .stack __data_end (NOLOAD) : AT(__data_end) { . += 0x10000; __stack_top = .; }
    ASSERT(__stack_top < 0x80900000, "RV64 kernel overlaps Q9Boot stream")
    /DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame .eh_frame.*) }
}
