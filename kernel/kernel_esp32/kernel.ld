ENTRY(_start)
SECTIONS {
 .iram 0x40080000 : { *(.iram.boot) *boot.o(.literal* .text*) }
 .kernel_iram 0x40084000 : {
   *flash_rom.o(.literal* .text*) *flash_bridge.o(.literal*)
   *entry.o(.literal*) *(.iram.vectors .iram.context)
   . = ALIGN(16);
 }
 __kernel_iram_start = ADDR(.kernel_iram);
 __kernel_iram_end = ADDR(.kernel_iram)+SIZEOF(.kernel_iram);
 .text 0x400e0000 : AT(0) { KEEP(*(.kernel.header)) KEEP(*(.literal.q9e_enter .text.q9e_enter)) *(.literal .literal.* .text .text.*) . = ALIGN(16); }
 .rodata (0x3f410000 + SIZEOF(.text)) : AT(SIZEOF(.text)) {
   *(.rodata .rodata.*) . = ALIGN(16);
 }
 __data_load = ADDR(.rodata) + SIZEOF(.rodata);
 .data 0x3ffb0000 : AT(SIZEOF(.text) + SIZEOF(.rodata)) {
   __data_start = .; *(.data .data.* .sdata .sdata.*) . = ALIGN(16); __data_end = .;
 }
 .bss (0x3ffb0000 + SIZEOF(.data)) (NOLOAD) : { __bss_start = .; *(.bss .bss.* .sbss .sbss.* COMMON) . = ALIGN(16); __bss_end = .; }
 __kernel_entry_offset = q9e_enter - 0x400e0000;
 __kernel_data_size = __bss_end - __data_start;
 __kernel_iram_load = 0x3f410000 + SIZEOF(.text) + SIZEOF(.rodata) + SIZEOF(.data);
 __kernel_flash_size = SIZEOF(.text) + SIZEOF(.rodata) + SIZEOF(.data) + SIZEOF(.kernel_iram) + 4;
 __heap_start = .;
 __heap_end = 0x3ffdc000;
 __boot_stack_top = 0x3ffe0000;
 __modules_start = 0x3f440000;
 __modules_end = 0x3f540000;
 ASSERT(ADDR(.iram)+SIZEOF(.iram) <= 0x40084000, "loader overlaps kernel IRAM")
 ASSERT(__kernel_iram_end <= 0x400a0000, "IRAM overlaps DRAM heap alias")
 ASSERT(__heap_start < __heap_end - 65536, "insufficient Q9 RAM")
 ASSERT(SIZEOF(.text)+SIZEOF(.rodata)+SIZEOF(.data) < 0x30000, "kernel flash overlaps modules")
 /DISCARD/ : { *(.eh_frame .comment .note.*) }
 .xtensa.info 0 : { *(.xtensa.info) }
 .xt.prop 0 : { *(.xt.prop*) }
 .xt.lit 0 : { *(.xt.lit*) }
}
PROVIDE(Cache_Read_Disable_rom = 0x40009ab8);
PROVIDE(Cache_Read_Enable_rom = 0x40009a84);
PROVIDE(Cache_Flush_rom = 0x40009a14);
PROVIDE(cache_flash_mmu_set_rom = 0x400095e0);

PROVIDE(esp_rom_spiflash_erase_sector = 0x40062ccc);
PROVIDE(esp_rom_spiflash_write = 0x40062d50);
