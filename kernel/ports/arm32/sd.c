/* Start the shared 32-bit kernel from a validated SD group or fall back to diagnostics. */
#include "q9_port.h"
#include "drivers.h"
#include "module_format.h"
#include "q9k_string.h"
#include "boot_sd.h"
#include "boot_fat.h"
#include "update.h"
#include "../../../driver/system/bcm/ram_update.h"

extern void zero_mirror(unsigned char);

static struct q9a_driver_instance sd;
static int start_sd(void)
{
    struct q9a_driver_services services = {
        .abi = Q9A_DRIVER_ABI, .mailbox = zero_property, .diagnostic = zero_mirror
    };
    if (bind_driver("sdpi", &sd) ||
        q9a_driver_call(&sd, Q9D_START, (uintptr_t)&services, sizeof services)) {
        return -1;
    }
    return 0;
}
void zero_sd_info(void)
{
    if (start_sd()) {
        Q9X_KPrintf("Cannot start sdpi\n");
        return;
    }
    if (q9a_driver_call(&sd, Q9D_PROBE, 0, 0)) return;
    const char *error = q9_mount_sd(sd);
    if (error) {
        Q9X_KPrintf("SD: %s\n", error);
        return;
    }
    void *image = (void *)Q9_UPDATE_STAGE;
    unsigned size = q9_boot_fat_read("q9zero.img", image, Q9_UPDATE_LIMIT);
    (void)f_mount(0, "", 0);
    if (size)
        Q9X_KPrintf("FAT32 /q9zero.img %u bytes CRC32 %08x\n", size, q9_update_crc(image, size));
    else
        Q9X_KPrintf("FAT32: cannot read /q9zero.img within staging limit\n");
}

static const struct { const char *name; uint16_t type; } required[] = {
    {"init",Q9X_MT_SYSTEM},{"ioman",Q9X_MT_SYSTEM},{"scf",Q9X_MT_FILEMAN},
    {"sczero",Q9X_MT_DRIVER},{"term",Q9X_MT_DESCRIPTOR},{"sdbind",Q9X_MT_DRIVER},
    {"fatfm",Q9X_MT_FILEMAN},{"dd",Q9X_MT_DESCRIPTOR},{"sysgo",Q9X_MT_PROGRAM},
    {"q9sh",Q9X_MT_PROGRAM}
};

int zero_system_boot;
uint32_t Q9X_PlatformBindModules(void)
{
    /* Keep boot modules visible to directory readers without exposing
     * low vectors, kernel globals or the boot stack to user mode. */
    extern const uint8_t _binary_bootmods_start[], _binary_bootmods_end[];
    size_t length = (uintptr_t)_binary_bootmods_end - (uintptr_t)_binary_bootmods_start;
    uint8_t *resident = Q9X_KAlloc(length);
    if (!resident) return Q9_ERR_MEMFUL;
    memcpy(resident, _binary_bootmods_start, length);
    zero_publish_code();
    if (!Q9X_ModDirScan(&Q9X_g.moddir, resident, length)) return Q9_ERR_BMID;
    if (start_sd() || q9_mount_sd(sd)) return 0;
    uint8_t *stage = (void *)Q9_UPDATE_STAGE;
    unsigned size = q9_boot_fat_read("q9boot.a32", stage, Q9_UPDATE_LIMIT);
    (void)f_mount(0, "", 0);
    if (!size) return 0;
    /* Validate the entire group before publishing any code or init data. */
    Q9X_ModDir candidate = Q9X_g.moddir;
    Q9X_ModDirEntry entries[Q9X_CFG_NMODULES];
    memcpy(entries, candidate.entries, sizeof entries);
    candidate.entries = entries;
    candidate.changed = NULL;
    candidate.release = NULL;
    unsigned first = candidate.count;
    for (unsigned off = 0; off < size;) {
        Q9X_ModDirEntry *e;
        unsigned previous = candidate.count;
        if (Q9X_ModDirInsert(&candidate, stage+off, size-off, &e) ||
            candidate.count == previous || (e->info.size & 3) ||
            !q9a_module_integrity(e->module, e->info.size))
            goto invalid;
        off += e->info.size;
    }
    for (unsigned i=0; i<sizeof required/sizeof required[0]; ++i) {
        Q9X_ModDirEntry *e;
        if (Q9X_ModDirFind(&candidate, required[i].name, required[i].type, &e))
            goto invalid;
    }
    uint8_t *image = Q9X_KAlloc(size);
    if (!image) goto invalid;
    memcpy(image,stage,size);
    zero_publish_code();
    unsigned count = candidate.count - first;
    if (Q9X_ModDirScan(&Q9X_g.moddir,image,size)!=count) return Q9_ERR_BMID;
    zero_system_boot=1;
    Q9X_KPrintf("ARM32 /q9boot.a32: %u modules, %u bytes\n",count,size);
    return 0;
invalid:
    Q9X_KPrintf("Rejected ARM32 bootfile\n");
    return 0;
}
/* FATFM expects a partition-relative device. Keep the same bounds as the
 * boot reader. The shared driver remains the sole owner of the card. */
static int64_t partition(void *ctx, uint64_t op, uintptr_t a, uintptr_t b)
{
    (void)ctx;
    if (op == Q9D_BLOCK_INFO) {
        if (!a || b != sizeof(struct q9a_block_info)) return -1;
        struct q9a_block_info info;
        if (q9a_driver_call(&sd, op, (uintptr_t)&info, sizeof info) ||
            info.sector_size != 512 || start + sectors > info.sectors) return -1;
        info.sectors = sectors;
        *(struct q9a_block_info *)a = info;
        return 0;
    }
    if (op == Q9D_BLOCK_SYNC) return q9a_driver_call(&sd, op, 0, 0);
    if ((op != Q9D_BLOCK_READ && op != Q9D_BLOCK_WRITE) ||
        !a || b != sizeof(struct q9a_block_read)) return -1;
    struct q9a_block_read request = *(const struct q9a_block_read *)a;
    if (!request.buffer || request.sector >= sectors) return -1;
    request.sector += start;
    return q9a_driver_call(&sd, op, (uintptr_t)&request, sizeof request);
}
struct q9a_driver_instance zero_disk(void)
{
    return (struct q9a_driver_instance){NULL,partition};
}
