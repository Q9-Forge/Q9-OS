/* Read-only SD boot adapter. Reuses the native Pi SD controller implementation;
 * it has its own bootstrap instance and requires no running kernel or IOMan. */
#include "../../../../include/q9driver.h"
#include "../../../../manager/fatfm/vendor/ff.h"
#include "../../../../manager/fatfm/vendor/diskio.h"
#include "../../../native/boot_info.h"
#include "../../../native/boot_modules.h"
#include "../../../core/boot_fat.h"
extern int q9_pi_mailbox(volatile uint32_t *);
extern void q9_pi_video_put(unsigned char);
extern int64_t q9a_driver_dispatch(void *,uint64_t,uintptr_t,uintptr_t);
static FATFS volume;
static int accept_sd(const unsigned char *data, unsigned size, void *context)
{
    (void)context;
    return q9_native_boot_valid(data,size);
}
static uint64_t start;
static uint32_t sectors;
static int sector_read(uint64_t sector,void *buffer)
{
    struct q9a_block_read r={sector,buffer};
    return (int)q9a_driver_dispatch(0,Q9D_BLOCK_READ,(uintptr_t)&r,sizeof(r));
}
DSTATUS disk_status(BYTE drive) { return drive || !sectors?STA_NOINIT:0; }
DSTATUS disk_initialize(BYTE drive) { return disk_status(drive); }
DRESULT disk_read(BYTE drive,BYTE *buffer,LBA_t sector,UINT count)
{
    if(disk_status(drive)) return RES_NOTRDY;
    if(!buffer || !count || sector>=sectors || count>sectors-sector) return RES_PARERR;
    for(UINT i=0;i<count;i++) if(sector_read(start+sector+i,buffer+512*i)) return RES_ERROR;
    return RES_OK;
}
DRESULT disk_ioctl(BYTE drive,BYTE command,void *buffer)
{ (void)drive;(void)command;(void)buffer;return RES_PARERR; }
const char *q9_boot_sd(struct q9a_boot_info *info,void *buffer,size_t capacity)
{
    struct q9a_driver_services services={0};
    services.abi=Q9A_DRIVER_ABI;services.mailbox=q9_pi_mailbox;services.diagnostic=q9_pi_video_put;
    struct q9a_block_info card;
    if(q9a_driver_dispatch(0,Q9D_START,(uintptr_t)&services,0) ||
       q9a_driver_dispatch(0,Q9D_BLOCK_INFO,(uintptr_t)&card,sizeof(card))) return "SD initialization failed";
    unsigned char boot[512];
    if(card.sector_size!=512 || sector_read(0,boot)) return "cannot read SD partition table";
    const unsigned char *p=boot+446;
    start=q9a_read32(p+8);uint32_t count=q9a_read32(p+12);
    if(boot[510]!=0x55 || boot[511]!=0xaa || (p[4]!=0xb && p[4]!=0xc) ||
       !start || !count || start+count>card.sectors) return "partition 1 is not valid FAT32";
    if(sector_read(start,boot)) return "cannot read FAT32 boot sector";
    uint32_t total=q9a_read32(boot+32),fat=q9a_read32(boot+36);
    unsigned reserved=q9a_read16(boot+14),spc=boot[13],fats=boot[16];
    if(boot[510]!=0x55 || boot[511]!=0xaa || q9a_read16(boot+11)!=512 ||
       q9a_read16(boot+17) || q9a_read16(boot+19) || q9a_read16(boot+22) || q9a_read16(boot+42) ||
       !spc || (spc&(spc-1)) || spc>128 || !reserved || !fat || (fats!=1 && fats!=2) ||
       !total || total>count || (uint64_t)reserved+(uint64_t)fat*fats>=total ||
       q9a_read32(boot+44)<2 || (q9a_read16(boot+40)&0x80)) return "invalid FAT32 volume";
    sectors=total;
    if(f_mount(&volume,"",1)!=FR_OK || volume.fs_type!=FS_FAT32) return "cannot mount FAT32";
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
