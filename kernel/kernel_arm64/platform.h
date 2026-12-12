#ifndef Q9A_PLATFORM_H
#define Q9A_PLATFORM_H
/* Loader layout. Each board keeps loader < module pool < kernel < raw stream
 * inside the first 16 MiB of RAM (Q9A_RESERVED_END), which the kernel never
 * allocates. */
#ifdef Q9A_BOARD_PI400
#define Q9A_IDENTITY_BLOCK_SIZE 0x00200000
#define Q9A_RAM_BASE 0x00000000
#define Q9A_BOOT_ADDRESS 0x00080000
#define Q9A_BOOT_POOL_ADDRESS 0x00100000
#define Q9A_KERNEL_ADDRESS 0x00200000
#define Q9A_BOOT_FILE_ADDRESS 0x00800000
#define Q9A_RAM_END 0x40000000
#define Q9A_UART_BASE 0xfe201000
#define Q9A_GICD_BASE 0xff841000
#define Q9A_GICC_BASE 0xff842000
#else
/* QEMU virt stores its 1-MiB device tree at the start of RAM only if the ELF
 * image leaves that space free, so the loader starts 1 MiB above it. */
#define Q9A_RAM_BASE 0x40000000
#define Q9A_FIRMWARE_TREE_ADDRESS Q9A_RAM_BASE
#define Q9A_FIRMWARE_TREE_LIMIT (Q9A_BOOT_ADDRESS - Q9A_RAM_BASE)
#define Q9A_BOOT_ADDRESS 0x40100000
#define Q9A_BOOT_POOL_ADDRESS 0x40200000
#define Q9A_KERNEL_ADDRESS 0x40300000
#define Q9A_BOOT_FILE_ADDRESS 0x40900000
/* RAM end of QEMU's 128-MiB profile, used only without a valid device tree. */
#define Q9A_RAM_END 0x48000000
/* Usable RAM ends at 4 GiB: Q9-System block maps carry 32-bit addresses and
 * Q9A_MMU=identity maps a 4-GiB VA space in 2-MiB blocks. */
#define Q9A_USABLE_LIMIT 0x100000000
#define Q9A_IDENTITY_BLOCK_SIZE 0x00200000
#define Q9A_UART_BASE 0x09000000
#define Q9A_GICD_BASE 0x08000000
#define Q9A_GICC_BASE 0x08010000
#endif
#define Q9A_RESERVED_END (Q9A_RAM_BASE + 0x01000000)
#define Q9A_BOOT_POOL_SIZE (Q9A_KERNEL_ADDRESS - Q9A_BOOT_POOL_ADDRESS)
#endif
