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

uint32_t Q9X_PlatformBindModules(void)
{
    extern int zero_system_boot;
    if (!zero_system_boot) return Q9_ERR_OK;
    if (start_sd() || q9_mount_sd(sd)) return Q9_ERR_BMID;
    (void)f_mount(NULL, "", 0);
    return Q9_ERR_OK;
}

uint32_t Q9X_PlatformBindSystem(void)
{
    return Q9X_BindKernel(ZERO_BOOT_BASE);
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

/* Read-only boot volume access for the radio firmware and private profile. */
static unsigned early_read(const char *name,void *dst,unsigned limit)
{
    if(f_mount(&volume,"",1)!=FR_OK) return 0;
    unsigned n=q9_boot_fat_read(name,dst,limit);
    (void)f_mount(NULL,"",0);
    return n;
}

#ifdef Q9_WIFI_SD_PROFILE
#include "q9wifi_profile.h"
int zero_wifi_profile(struct q9_wifi_join *join)
{
    uint8_t data[Q9_PROFILE_SIZE]={0};
    unsigned n=early_read(Q9_WIFI_PROFILE_PATH,data,sizeof data);
    int ok=q9_profile_unpack(join,data,n);
    q9_clear_private(data,sizeof data);
    q9_clear_private(&volume,sizeof volume);
    return ok;
}
#endif

unsigned zero_firmware_read(const char *path,void *dst,unsigned limit)
{
    char name[160]=Q9_BOOT_DIRECTORY;
    unsigned i=sizeof(Q9_BOOT_DIRECTORY)-1;
    while(*path && i<sizeof name-1) name[i++]=*path++;
    name[i]=0;
    return *path?0:early_read(name,dst,limit);
}
