/* Pi 400 SD bootstrap contract. The first 16 MiB never enters the arena.
 * 8..9 MiB holds the boot stream, 14..16 MiB the warm-boot DTB and jump.
 * The loader verifies the shared block against the firmware memory map. */
#ifndef Q9_PI_MEMORY_LAYOUT_H
#define Q9_PI_MEMORY_LAYOUT_H
#define Q9_PI_SHARED_BASE 0x00c00000U
#define Q9_PI_SHARED_SIZE 0x00200000U
#define Q9_PI_XHCI_POOL Q9_PI_SHARED_BASE
#define Q9_PI_XHCI_BYTES 0x40000U
#define Q9_PI_MAILBOX_BUFFER (Q9_PI_SHARED_BASE + Q9_PI_XHCI_BYTES)
#define Q9_PI_MAILBOX_BYTES 4096U
#define Q9_PI_AUDIO_POOL (Q9_PI_MAILBOX_BUFFER + Q9_PI_MAILBOX_BYTES)
#define Q9_PI_AUDIO_BYTES 0x10000U
#endif
