/* The shared BIOS loads a 64 KiB loader, 2 MiB disk slot and boot stream.
 * Use the empty disk slot for the Multiboot shim. Stage the stream above
 * the linked kernel before clearing its BSS, then enter as on QEMU. */
.code32
.text
.global _start
_start:
    cli
    cld
    mov 24(%ebx),%ebp
#ifdef Q9_SATA_BOOT
    mov $0x780000,%esp
    sub $12,%esp
    push %ebp
    call select_disk_stream
    add $16,%esp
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
    mov $(LOADER_END-0x100000),%ecx
    rep stosb
    mov $0x210000,%esi
    mov $0x100000,%edi
    mov $LOADER_BYTES,%ecx
    rep movsb
    mov $0x600000,%esi
    mov $0x400000,%edi
    mov $KERNEL_BYTES,%ecx
    rep movsb
    mov $(STACK_TOP-0x400000-KERNEL_BYTES),%ecx
    rep stosb
    mov $0x2badb002,%eax
    mov $ENTRY_PC,%edx
    jmp *%edx
