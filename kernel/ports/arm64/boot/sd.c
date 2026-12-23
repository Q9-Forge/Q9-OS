/* Read-only SD boot adapter. Reuses the native Pi SD controller implementation;
 * it has its own bootstrap instance and requires no running kernel or IOMan. */
#include "../../../../include/q9driver.h"
#include "../../../core/boot_sd.h"
#include "../../../native/boot_info.h"
#include "../../../native/boot_modules.h"
#include "../../../core/boot_fat.h"
extern int q9_pi_mailbox(volatile uint32_t *);
extern void q9_pi_video_put(unsigned char);
extern int64_t q9a_driver_dispatch(void *,uint64_t,uintptr_t,uintptr_t);
#if Q9_BOOT_TIMING
#include "../../../native/boot_timing.h"
static uint64_t initialized, mounted, read_done, checked;
void q9_sd_timing(void (*put)(const char *), uint64_t hz)
{
    boot_stamp(put,"SD",hz,initialized);
    boot_stamp(put,"FAT",hz,mounted);
    boot_stamp(put,"read",hz,read_done);
    boot_stamp(put,"validated",hz,checked);
}
#define SD_MARK(name) (name = q9k64_counter())
#else
#define SD_MARK(name) ((void)0)
#endif
static int accept_sd(const unsigned char *data, unsigned size, void *context)
{
    (void)context;
    SD_MARK(read_done);
    int valid=q9_native_boot_valid(data,size);
    SD_MARK(checked);
    return valid;
}
const char *q9_boot_sd(struct q9a_boot_info *info,void *buffer,size_t capacity)
{
    struct q9a_driver_services services={0};
    services.abi=Q9A_DRIVER_ABI;services.mailbox=q9_pi_mailbox;services.diagnostic=q9_pi_video_put;
    if(q9a_driver_dispatch(0,Q9D_START,(uintptr_t)&services,0)) return "SD initialization failed";
    SD_MARK(initialized);
    const char *error=q9_mount_sd((struct q9a_driver_instance){0,q9a_driver_dispatch});
    if(error) return error;
    SD_MARK(mounted);
    int backup=0;
    unsigned size=q9_boot_select(buffer,capacity<Q9A_BOOT_FILE_LIMIT?capacity:Q9A_BOOT_FILE_LIMIT,
                                 accept_sd,0,&backup);
    (void)f_mount(0,"",0);
    if(!size) return "no valid q9boot or q9boot.old";
    if(backup) {
        const char *msg="Q9 boot: SD /q9boot.old\r\n";
        while(*msg) q9_pi_video_put(*msg++);
    }
    *info=(struct q9a_boot_info){Q9A_BOOT_FILE_MAGIC,size,buffer,q9_pi_video_put};
    return 0;
}
