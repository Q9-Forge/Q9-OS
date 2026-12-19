/* The firmware stage owns a read-only instance of the same SD driver as Q9. */
#include "../../core/boot_output.h"
#include "q9_port.h"
#include "q9driver.h"
#include "q9k_config.h"
#include "q9k_moddir.h"
#include "q9k_string.h"
#include "boot_sd.h"
#include "boot_fat.h"

extern int zero_property(volatile uint32_t *);
extern void zero_uart_write(unsigned char);
extern int64_t q9a_driver_dispatch(void *,uint64_t,uintptr_t,uintptr_t);
extern const uint8_t recovery[], recovery_end[];

void zero_mirror(unsigned char ch) { zero_uart_write(ch); }

static const struct { const char *name; uint16_t type; } required[] = {
    {"kernel",Q9X_MT_SYSTEM},{"sdpi",Q9X_MT_DRIVER},{"vidpi",Q9X_MT_DRIVER},
    {"winman",Q9X_MT_DRIVER},{"init",Q9X_MT_SYSTEM},{"ioman",Q9X_MT_SYSTEM},
    {"scf",Q9X_MT_FILEMAN},{"sczero",Q9X_MT_DRIVER},{"term",Q9X_MT_DESCRIPTOR},
    {"sdbind",Q9X_MT_DRIVER},{"fatfm",Q9X_MT_FILEMAN},{"dd",Q9X_MT_DESCRIPTOR},
    {"sysgo",Q9X_MT_PROGRAM}
};

static int accept(const uint8_t *image, unsigned size, void *context)
{
    unsigned *attempted = context;
    *attempted = 1;
    Q9X_ModDir dir;
    static Q9X_ModDirEntry entries[Q9X_CFG_NMODULES];
    Q9X_ModDirInit(&dir, entries, Q9X_CFG_NMODULES);
    for (unsigned off = 0; off < size;) {
        unsigned n = q9_boot_module(image+off, size-off, Q9X_MODULE_SYNC);
        if (!n || (n & 3)) return 0;
        if (!off && (!q9_boot_kernel(image) || (q9a_read32(image+36) & 3))) return 0;
        unsigned previous = dir.count;
        if (Q9X_ModDirInsert(&dir, image+off, n, NULL) || dir.count != previous+1) return 0;
        off += n;
    }
    for (unsigned i=0; i<sizeof required/sizeof required[0]; ++i) {
        Q9X_ModDirEntry *e;
        if (Q9X_ModDirFind(&dir,required[i].name,required[i].type,&e)) return 0;
    }
    return 1;
}

void sd_boot(void)
{
    Q9X_ConsoleInit();
    uint8_t *image = (void *)ZERO_BOOT_BASE;
    struct q9a_driver_services services = {
        .abi=Q9A_DRIVER_ABI, .mailbox=zero_property, .diagnostic=zero_uart_write
    };
    unsigned size=0, attempted=0;
    int backup=0;
#ifdef Q9_RAM_SYSTEM
    unsigned embedded=(uintptr_t)recovery_end-(uintptr_t)recovery;
    if (embedded<=Q9_BOOT_LIMIT && accept(recovery,embedded,&attempted)) {
        memcpy(image,recovery,embedded);
        if (Q9_BOOT_DEBUG) Q9X_KPrintf("ARM32 RAM q9boot: %u bytes\n",embedded);
        void (*entry)(unsigned,unsigned)=(void *)(image+q9a_read32(image+36));
        entry(embedded,1);
        return;
    }
#endif
    if (!q9a_driver_dispatch(NULL,Q9D_START,(uintptr_t)&services,sizeof services) &&
        !q9_mount_sd((struct q9a_driver_instance){NULL,q9a_driver_dispatch})) {
        size=q9_boot_select(image,Q9_BOOT_LIMIT,accept,&attempted,&backup);
        (void)f_mount(NULL,"",0);
    }
    unsigned system = size != 0;
    if (!system) {
        if (attempted) Q9X_KPrintf("Rejected ARM32 bootfile\n");
        size=(uintptr_t)recovery_end-(uintptr_t)recovery;
        memcpy(image,recovery,size);
    } else {
        if (backup || Q9_BOOT_DEBUG) Q9X_KPrintf("ARM32 /%s: %u bytes\n",backup ? Q9_BOOT_BACKUP : Q9_BOOT_PRIMARY,size);
    }
    void (*entry)(unsigned,unsigned)=(void *)(image+q9a_read32(image+36));
    entry(size,system);
}
