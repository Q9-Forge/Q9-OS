/* The 32-bit BIOS shim must keep the linked kernel layout. Other modules
 * may change editions, but must satisfy the same ordered boot contract. */
#include "../../core/boot_output.h"
#include "q9boot_slots.h"
#include "q9k_string.h"

struct stream { const uint8_t *bytes; unsigned size; };
extern unsigned sata_boot_read(void *, unsigned, int (*)(const uint8_t *, unsigned, void *),
                               void *, int *);
extern void boot_report(const char *);

static int compatible(const uint8_t *data,unsigned size,void *context)
{
    const struct stream *s=context;
    const uint8_t *base=s->bytes;
    unsigned left=s->size;
    while(left && size) {
        unsigned n=q9_boot_module(data,size,Q9X_MODULE_SYNC);
        unsigned m=q9_boot_module(base,left,Q9X_MODULE_SYNC);
        if(!n || !m || !q9_boot_same_module(data,base)) return 0;
        if(base==s->bytes && (n!=m || !q9_boot_kernel(data) || memcmp(data,base,n))) return 0;
        data+=n;size-=n;base+=m;left-=m;
    }
    return !size && !left;
}

void select_disk_stream(uint32_t *module)
{
    struct stream recovery={(void *)module[0],module[1]-module[0]};
    int backup=0;
    /* BIOS checks that 1..16 MiB is usable. Keep the read buffer above
     * the kernel, its BSS, the staged stream and the protected mode stack. */
    unsigned size=sata_boot_read((void *)0x800000,Q9_BOOT_LIMIT,compatible,&recovery,&backup);
    if(size) {
        module[0]=0x800000;
        module[1]=module[0]+size;
        if (backup || Q9_BOOT_DEBUG) boot_report(backup?"Q9Boot: Q9X64/q9boot.old\r\n":"Q9Boot: Q9X64/q9boot\r\n");
    } else boot_report("Q9Boot: embedded x86-64 recovery\r\n");
}
