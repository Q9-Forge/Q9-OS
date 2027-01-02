/* Q9L1 kernel offset of the Multiboot shim, preceded by its byte count. */
#define PC_SHIM 0x810

/* Private Multiboot extension for EFI video and the optional SATA buffer. */
#define PC_EFI_SHIM_MAGIC 0x33453951
#define PC_EFI_DISK_FLAG 0x80000000
#define PC_EFI_DISK_SLOT 64
#define PC_EFI_VIDEO_SLOT 80
#define PC_EFI_INFO 0x700000
#define PC_EFI_TRAMPOLINE 0x701000
#define PC_EFI_MAP 0x702000
#define PC_EFI_STACK 0x780000
