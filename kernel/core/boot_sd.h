/* Read-only FAT32 boot partition adapter. One mounted drive per bootstrap. */
#pragma once
#include "../../include/q9driver.h"
#include "../../manager/fatfm/vendor/ff.h"
#include "../../manager/fatfm/vendor/diskio.h"
#include "module_bytes.h"
static struct q9a_driver_instance boot_disk;
static FATFS volume;
static uint64_t start;
static uint32_t sectors;
static int sector_read(uint64_t sector,void *buffer)
{
    struct q9a_block_read r={sector,buffer};
    return (int)q9a_driver_call(&boot_disk,Q9D_BLOCK_READ,(uintptr_t)&r,sizeof(r));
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
static const char *q9_mount_sd(struct q9a_driver_instance driver)
{
    boot_disk=driver;
    sectors=0;
    struct q9a_block_info card;
    if(q9a_driver_call(&boot_disk,Q9D_BLOCK_INFO,(uintptr_t)&card,sizeof(card))) return "SD initialization failed";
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
    if(f_mount(&volume,"",1)!=FR_OK || volume.fs_type!=FS_FAT32) {
        (void)f_mount(0,"",0);
        sectors=0;
        return "cannot mount FAT32";
    }
    return 0;
}
