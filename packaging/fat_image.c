/* Host-only FatFs backend. The only disk is a newly created regular file. */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "ff.h"
#include "diskio.h"

/* Volume size in MiB (release.py --fat-size). Larger volumes use 4 KiB clusters so the
 * two FATs stay small enough to mount and scan quickly on the target. */
#ifndef Q9_FAT_MIB
#define Q9_FAT_MIB 128u
#endif
#define SECTORS ((unsigned)Q9_FAT_MIB * 2048u)
#define CLUSTER (Q9_FAT_MIB > 512u ? 4096u : 512u)
static FILE *image;
DSTATUS disk_initialize(BYTE n) { return n ? STA_NOINIT : 0; }
DSTATUS disk_status(BYTE n) { return disk_initialize(n); }
static int seek_sector(BYTE n, LBA_t lba, UINT count)
{
    return n || lba >= SECTORS || count > SECTORS-lba || fseek(image, lba*512L, SEEK_SET);
}
DRESULT disk_read(BYTE n, BYTE *p, LBA_t lba, UINT count)
{
    return !seek_sector(n,lba,count) && fread(p,512,count,image)==count ? RES_OK : RES_ERROR;
}
DRESULT disk_write(BYTE n, const BYTE *p, LBA_t lba, UINT count)
{
    return !seek_sector(n,lba,count) && fwrite(p,512,count,image)==count ? RES_OK : RES_ERROR;
}
DRESULT disk_ioctl(BYTE n, BYTE op, void *p)
{
    if (n) return RES_PARERR;
    switch (op) {
    case CTRL_SYNC: return fflush(image) ? RES_ERROR : RES_OK;
    case GET_SECTOR_COUNT: *(LBA_t*)p=SECTORS; return RES_OK;
    case GET_BLOCK_SIZE: *(DWORD*)p=1; return RES_OK;
    default: return RES_PARERR;
    }
}
#define CHECK(x) do { FRESULT e=(x); if(e){fprintf(stderr,"%s failed (%d)\n",#x,e);exit(1);} } while(0)
static void transfer(char *path, int verify)
{
    if (!verify) {
        for (char *p=path; *p; ++p) if (*p=='/') {
            *p=0;
            FRESULT r=f_mkdir(path);
            if (r!=FR_OK && r!=FR_EXIST) exit(1);
            *p='/';
        }
    }
    FILE *src=fopen(path,"rb");
    if (!src) exit(1);
    FIL dest;
    CHECK(f_open(&dest,path,verify ? FA_READ : FA_CREATE_NEW|FA_WRITE));
    BYTE buf[8192], copy[8192];
    UINT n, got;
    while ((n=fread(buf,1,sizeof buf,src))) {
        if (verify) {
            CHECK(f_read(&dest,copy,n,&got));
            if (got!=n || memcmp(buf,copy,n)) exit(1);
        } else {
            CHECK(f_write(&dest,buf,n,&got));
            if (got!=n) exit(1);
        }
    }
    if (ferror(src) || (verify && !f_eof(&dest))) exit(1);
    fclose(src);
    CHECK(f_close(&dest));
}
int main(int argc, char **argv)
{
    FATFS fs;
    BYTE work[8192];
    MKFS_PARM fmt={.fmt=FM_FAT32,.n_fat=2,.au_size=CLUSTER};
    /* Arguments: image, volume label, files. Without files the volume stays empty. */
    if (argc<3 || !(image=fopen(argv[1],"w+bx"))) return 1;
    if (fseek(image,SECTORS*512L-1,SEEK_SET) || fputc(0,image)==EOF) return 1;
    CHECK(f_mkfs("",&fmt,work,sizeof work));
    for (int pass=0; pass<2; ++pass) {
        CHECK(f_mount(&fs,"",1));
        if (fs.fs_type!=FS_FAT32 || !fs.volbase) return 1;
        if (!pass) CHECK(f_setlabel(argv[2]));
        for (int i=3;i<argc;i++) transfer(argv[i],pass);
        CHECK(f_mount(NULL,"",0));
        if (fclose(image)) return 1;
        if (!pass && !(image=fopen(argv[1],"rb"))) return 1;
    }
    return 0;
}
