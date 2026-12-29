/* The shared BIOS loads a 64 KiB loader, 2 MiB disk slot and boot stream.
 * Only standalone images use the disk slot for the shim. Stage the stream above
 * the linked kernel before clearing its BSS, then enter as on QEMU. */
#include "handoff.h"
.code32
.text
.global _start
_start:
    cli
    cld
    mov 24(%ebx),%ebp
#ifdef Q9_SATA_BOOT
    mov $0x780000,%esp
    mov $0x800000,%eax
    mov (%ebx),%edx
    and $PC_EFI_DISK_FLAG,%edx
    jz 2f
    mov PC_EFI_DISK_SLOT(%ebx),%eax
2:
    sub $4,%esp
    push %edx
    push %eax
    push %ebp
    call select_disk_stream
    add $16,%esp
    test %eax,%eax
    jnz 1f
0:  hlt
    jmp 0b
1:
#endif
    mov (%ebp),%esi
    mov 4(%ebp),%ecx
    sub %esi,%ecx
    mov $0x600000,%edi
    mov %edi,(%ebp)
    rep movsb
    mov %edi,4(%ebp)
    xor %eax,%eax
    mov $0x100000,%edi
#ifdef Q9_SATA_BOOT
    /* Clear all shim state. The selected kernel may have different tables. */
    mov $0x100000,%ecx
    rep stosb
    mov $(0x600000+PC_SHIM),%esi
    mov $0x100000,%edi
    mov -4(%esi),%ecx
#else
    mov $(LOADER_END-0x100000),%ecx
    rep stosb
    mov $0x210000,%esi
    mov $0x100000,%edi
    mov $LOADER_BYTES,%ecx
#endif
    rep movsb
    mov $0x600000,%esi
    mov $0x400000,%edi
#ifdef Q9_SATA_BOOT
    mov 4(%esi),%ecx
    rep movsb
    mov $0x600000,%ecx
    sub %edi,%ecx
#else
    mov $KERNEL_BYTES,%ecx
    rep movsb
    mov $(STACK_TOP-0x400000-KERNEL_BYTES),%ecx
#endif
    rep stosb
    mov $0x2badb002,%eax
    mov $ENTRY_PC,%edx
    jmp *%edx
