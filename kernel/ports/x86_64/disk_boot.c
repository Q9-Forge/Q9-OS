/* Select a sealed kernel with its own long-mode shim and matching profile. */
#include "../../core/boot_output.h"
#include "q9boot_slots.h"
#include "handoff.h"

struct stream { const uint8_t *bytes; unsigned size; int efi; };
extern unsigned sata_boot_read(void *, unsigned, int (*)(const uint8_t *, unsigned, void *),
                               void *, int *);
extern void boot_report(const char *);

static int valid_kernel(const uint8_t *p, unsigned n)
{
    if (n < PC_SHIM + 17 + 4 || n > 0x200000 - 65536 ||
        !q9_boot_kernel(p) || q9a_read32(p+36) != 0x800 ||
        q9a_read32(p+44) > 0x200000 - 65536 - n ||
        q9a_read32(p+48) != 65536 || p[0x800] != 0xe9 ||
        q9a_read32(p+PC_SHIM-8) != 0x314c3951) return 0;
    unsigned bytes = q9a_read32(p+PC_SHIM-4);
    unsigned jump = q9a_read32(p+0x801);
    return bytes > 16 && bytes <= n - PC_SHIM - 4 &&
           q9a_read32(p+PC_SHIM) == 0x1badb002 &&
           jump >= PC_SHIM + bytes - 0x805 && jump < n - 4 - 0x805;
}

static int compatible(const uint8_t *data,unsigned size,void *context)
{
    const struct stream *s=context;
    const uint8_t *base=s->bytes;
    unsigned left=s->size;
    while(left && size) {
        unsigned n=q9_boot_module(data,size,Q9X_MODULE_SYNC);
        unsigned m=q9_boot_module(base,left,Q9X_MODULE_SYNC);
        if(!n || !m || !q9_boot_same_module(data,base)) return 0;
        if (base == s->bytes && (!valid_kernel(data,n) ||
            (s->efi && q9a_read32(data+PC_SHIM+12) != PC_EFI_SHIM_MAGIC))) return 0;
        data+=n;size-=n;base+=m;left-=m;
    }
    return !size && !left;
}

int select_disk_stream(uint32_t *module, void *buffer, int efi)
{
    struct stream recovery={(void *)module[0],module[1]-module[0],efi};
    if (!recovery.size || recovery.size > Q9_BOOT_LIMIT ||
        !compatible(recovery.bytes,recovery.size,&recovery)) return 0;
    int backup=0;
    unsigned size=sata_boot_read(buffer,Q9_BOOT_LIMIT,compatible,&recovery,&backup);
    if(size) {
        module[0]=(uintptr_t)buffer;
        module[1]=module[0]+size;
        if (backup || Q9_BOOT_DEBUG) boot_report(backup?"Q9Boot: Q9X64/q9boot.old\r\n":"Q9Boot: Q9X64/q9boot\r\n");
    } else boot_report("Q9Boot: embedded x86-64 recovery\r\n");
    return 1;
}
