#include "../../ioman/core/paths.h"
/* Q9 FAT32 file manager. FatFs owns disk layout; this adapter owns Q9 path,
 * mode, directory-record and error semantics. Mutable state is per instance.
 * IOMan serializes calls to each instance. The block driver is always called through its own context gate. */
#include "../../include/q9errno.h"
#include <string.h>
#include "../../include/q9io_abi.h"
#include "../../include/q9block_manager.h"
#include "../../include/q9directory.h"
#include "vendor/ff.h"
#include "vendor/diskio.h"
static struct q9_block_manager_config config;
static FATFS volume;
static uint64_t partition_start;
static uint32_t partition_sectors;
static unsigned configured,mounted,broken;
/* Per-volume, serialized by IOMan. No references to a caller or path survive. */
static struct { uint32_t next, available; } space_scan;
static struct path {
    unsigned mode,used;
    uint32_t position,index;
    char name[256];
    unsigned char record[32];
    union { FIL file; DIR dir; } object;
} paths[32];
static uint32_t little32(const unsigned char *p)
{ return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
static unsigned little16(const unsigned char *p) { return p[0]|(unsigned)p[1]<<8; }
static int error(FRESULT r)
{
    switch(r) {
    case FR_OK:return 0;
    case FR_NO_FILE:case FR_NO_PATH:return -216;
    case FR_INVALID_NAME:return -215;
    case FR_EXIST:return -218;
    case FR_DENIED:case FR_WRITE_PROTECTED:return -214;
    case FR_LOCKED:return -253;
    case FR_TOO_MANY_OPEN_FILES:return -200;
    case FR_INVALID_OBJECT:return -201;
    case FR_NOT_ENOUGH_CORE:return -207;
    case FR_NO_FILESYSTEM:case FR_INVALID_DRIVE:return -249;
    case FR_NOT_READY:return -246;
    default:return -244;
    }
}
static int block(uint64_t op,uint64_t sector,void *buffer)
{
    struct q9a_block_read r={sector,buffer};
    int n=(int)q9a_driver_call(&config.block,op,(uintptr_t)&r,sizeof(r));
    if(n) broken=1;
    return n;
}
DSTATUS disk_initialize(BYTE drive) { return disk_status(drive); }
DSTATUS disk_status(BYTE drive) { return drive || !partition_sectors || broken?STA_NOINIT:0; }
DRESULT disk_read(BYTE drive,BYTE *out,LBA_t sector,UINT count)
{
    if(disk_status(drive)) return RES_NOTRDY;
    if(!out || !count || sector>=partition_sectors || count>partition_sectors-sector) return RES_PARERR;
    for(UINT i=0;i<count;i++) if(block(Q9D_BLOCK_READ,partition_start+sector+i,out+512*i)) return RES_ERROR;
    return RES_OK;
}
DRESULT disk_write(BYTE drive,const BYTE *in,LBA_t sector,UINT count)
{
    if(disk_status(drive)) return RES_NOTRDY;
    if(!(config.mode&2)) return RES_WRPRT;
    if(!in || !count || sector>=partition_sectors || count>partition_sectors-sector) return RES_PARERR;
    /* Invalidate partial counts before any write to the scanned FAT. */
    if (space_scan.next && sector < volume.fatbase + volume.fsize &&
        sector + count > volume.fatbase) space_scan.next = 0;
    for(UINT i=0;i<count;i++) if(block(Q9D_BLOCK_WRITE,partition_start+sector+i,(void *)(in+512*i))) return RES_ERROR;
    return RES_OK;
}
DRESULT disk_ioctl(BYTE drive,BYTE command,void *buffer)
{
    if(disk_status(drive)) return RES_NOTRDY;
    if(command==CTRL_SYNC) {
        if(q9a_driver_call(&config.block,Q9D_BLOCK_SYNC,0,0)) { broken=1;return RES_ERROR; }
        return RES_OK;
    }
    if(!buffer) return RES_PARERR;
    if(command==GET_SECTOR_COUNT) *(LBA_t *)buffer=partition_sectors;
    else if(command==GET_SECTOR_SIZE) *(WORD *)buffer=512;
    else if(command==GET_BLOCK_SIZE) *(DWORD *)buffer=1;
    else return RES_PARERR;
    return RES_OK;
}
static int mount_volume(void)
{
    if(!configured) return -246;
    if(broken) return -244;
    if(mounted) return 0;
    struct q9a_block_info info;
    if(q9a_driver_call(&config.block,Q9D_BLOCK_INFO,(uintptr_t)&info,sizeof(info))) return -246;
    if(info.sector_size!=512 || info.sectors<2) return -249;
    if(info.read_only) config.mode&=~2U;
    unsigned char boot[512];
    if(block(Q9D_BLOCK_READ,0,boot)) return -244;
    if(boot[510]!=0x55 || boot[511]!=0xaa) return -249;
    uint32_t start=0,count;
    if(config.partition==Q9_BLOCK_MANAGER_VOLUME) {
        if(info.sectors>UINT32_MAX) return -249;
        count=(uint32_t)info.sectors;
    } else {
        const unsigned char *p=boot+446+16*(config.partition-1);
        start=little32(p+8);count=little32(p+12);
        if((p[4]!=0xb && p[4]!=0xc) || !start || !count || (uint64_t)start+count>info.sectors) return -249;
        if(block(Q9D_BLOCK_READ,start,boot)) return -244;
    }
    /* Expose only a validated primary FAT32 partition, never the whole card.
     * FatFs then checks FAT capacity, cluster counts and root layout itself. */
    uint32_t total=little32(boot+32),fat=little32(boot+36);
    unsigned reserved=little16(boot+14),spc=boot[13],fats=boot[16];
    if(boot[510]!=0x55 || boot[511]!=0xaa || little16(boot+11)!=512 ||
       little16(boot+17) || little16(boot+19) || little16(boot+22) || little16(boot+42) ||
       !spc || (spc&(spc-1)) || spc>128 || !reserved || !fat || (fats!=1 && fats!=2) ||
       !total || total>count || (uint64_t)reserved+(uint64_t)fat*fats>=total ||
       little32(boot+44)<2 || (little16(boot+40)&0x80)) return -249;
    partition_start=start;partition_sectors=total;
    FRESULT r=f_mount(&volume,"",1);
    if(r || volume.fs_type!=FS_FAT32) { (void)f_mount(0,"",0);partition_sectors=0;return r?error(r):-249; }
    /* FatFs checks the FSInfo signatures. Reject impossible counts (the
       root owns at least one cluster), stale full hints and dirty media.
       The allocation cursor remains independent of the on-disk hint. */
    if (!volume.free_clst || volume.free_clst >= volume.n_fatent-2) {
        volume.free_clst = UINT32_MAX;
    } else {
        if (block(Q9D_BLOCK_READ,partition_start+reserved,boot)) {
            (void)f_mount(0,"",0);
            partition_sectors=0;
            return -244;
        }
        if ((little32(boot+4) & 0x0c000000U) != 0x0c000000U)
            volume.free_clst = UINT32_MAX;
    }
    mounted=1;return 0;
}
/* Read at most 32 FAT32 sectors per call. A later caller can finish an
 * interrupted scan. Publish only the complete count to FatFs. */
static int space_step(void)
{
    if (volume.free_clst <= volume.n_fatent - 2) return 0;
    unsigned char sector[FF_MIN_SS];
    const unsigned entries = sizeof sector / 4;
    if (!space_scan.next) {
        space_scan.next = 2; /* entries 0 and 1 are reserved */
        space_scan.available = 0;
    }
    for (unsigned batch=0; batch<32; ++batch) {
        uint32_t index = space_scan.next / entries;
        LBA_t lba = volume.fatbase + index;
        if (index >= volume.fsize) return -249;
        /* A dirty window is newer than the underlying disk. */
        const unsigned char *data = volume.win;
        if (volume.winsect != lba) {
            if (disk_read(0,sector,lba,1) != RES_OK) return -244;
            data = sector;
        }
        for (unsigned i=space_scan.next % entries; i<entries; ++i) {
            if (!(little32(data+4*i) & 0x0fffffffU)) ++space_scan.available;
            if (++space_scan.next == volume.n_fatent) {
                volume.free_clst = space_scan.available;
                volume.fsi_flag |= 1;
                space_scan.next = 0;
                return 0;
            }
        }
    }
    return -Q9_ERR_EAGAIN;
}

static int pathname(const char *input,char out[256])
{
    const char *suffix = q9_device_suffix(config.device,input);
    if (!suffix) return -215;
    unsigned i = (unsigned)(suffix - input);
    /* Optional logical root for builds sharing a FAT boot partition. */
#ifdef Q9_FAT_ROOT
    static const char root[]=Q9_FAT_ROOT;
    _Static_assert(sizeof(root)>1 && sizeof(root)<255,"invalid FAT root length");
    unsigned n=sizeof(root)-1;
    memcpy(out,root,sizeof(root));
    if(!input[i] || (input[i]=='/' && !input[i+1])) return 0;
#else
    if(!input[i]) { out[0]='/';out[1]=0;return 0; }
    unsigned n=0;
#endif
    do {
        unsigned char c=(unsigned char)input[i++];
        if(n==255 || (c && (c<32 || c>126 || c==':' || c=='\\'))) return -215;
        out[n++]=(char)c;
        if(!c) break;
    } while(1);
    return 0;
}
static int same_name(const char *a,const char *b)
{
    do { unsigned x=(unsigned char)*a++,y=(unsigned char)*b++;
        if(x>='a'&&x<='z') x-=32;if(y>='a'&&y<='z') y-=32;
        if(x!=y) return 0;if(!x) return 1;
    } while(1);
}
static int fd_info(struct path *p,FILINFO *info)
{
    memset(info,0,sizeof(*info));
    if(p->name[0]=='/' && !p->name[1]) { info->fattrib=AM_DIR;return 0; }
    FRESULT r=f_stat(p->name,info);
    if(!r && !(p->mode&Q9A_MODE_DIR)) info->fsize=f_size(&p->object.file);
    return error(r);
}
static void descriptor(const FILINFO *info,unsigned char out[256])
{
    memset(out,0,256);
    out[0]=(unsigned char)((info->fattrib&AM_DIR?0x80:0)|(info->fattrib&AM_RDO?0x2d:0x3f));
    out[3]=(unsigned char)((info->fdate>>9)+80);out[4]=(info->fdate>>5)&15;out[5]=info->fdate&31;
    out[6]=info->ftime>>11;out[7]=(info->ftime>>5)&63;out[8]=1;
    for(unsigned i=0;i<4;i++) out[9+i]=(unsigned char)(info->fsize>>(24-8*i));
}
static int open_path(unsigned id,const char *name,unsigned mode,uint32_t permissions,uint32_t initial)
{
    if(id>=32 || paths[id].used) return -201;
    unsigned allowed=mode&0x100?(0x2100U|0x10U|0x20U|0x40U|7U):(0x80U|0x40U|7U);
    if(mode&~allowed || ((mode&Q9A_MODE_DIR)&&(mode&2))) return -Q9_ERR_BMODE;
    if((mode&2) && !(config.mode&2)) return -214;
    struct path *p=&paths[id];memset(p,0,sizeof(*p));
    int n=pathname(name,p->name);if(n) return n;
    for(unsigned i=0;i<32;i++) if(paths[i].used && same_name(paths[i].name,p->name) &&
        ((mode|paths[i].mode)&Q9A_MODE_SHARE)) return -253;
    FRESULT r;
    if(mode&Q9A_MODE_DIR) r=f_opendir(&p->object.dir,p->name);
    else {
        BYTE access=(mode&2)?FA_WRITE:0;
        if((mode&5) || !access) access|=FA_READ;
        if(mode&0x100) {
            if(!(mode&2)) return -Q9_ERR_BMODE;
            access|=(mode&Q9A_MODE_EXCL)?FA_CREATE_NEW:(mode&Q9A_MODE_APPEND)?FA_OPEN_ALWAYS:FA_CREATE_ALWAYS;
        }
        r=f_open(&p->object.file,p->name,access);
    }
    if(r) return error(r);
    p->used=1;p->mode=mode;
    if(!(mode&Q9A_MODE_DIR) && (mode&0x100)) {
        if(mode&Q9A_MODE_SIZE) {
            r=f_lseek(&p->object.file,initial);
            if(!r && f_tell(&p->object.file)!=initial) r=FR_DENIED;
            if(!r) r=f_truncate(&p->object.file);
        }
        if(!r) r=f_lseek(&p->object.file,mode&Q9A_MODE_APPEND?f_size(&p->object.file):0);
        if(!r) r=f_sync(&p->object.file);
        /* FAT stores only a shared read-only attribute, not Unix owner/group. */
        if(!r) r=f_chmod(p->name,permissions&0x222?0:AM_RDO,AM_RDO);
        if(r) { (void)f_close(&p->object.file);p->used=0;return error(r); }
        p->position=(uint32_t)f_tell(&p->object.file);
    }
    return 0;
}
/* Only leaf names: the open directory determines the device and parent. */
static int rename_leaf(const char *parent,const char *leaf,char out[256])
{
    size_t n=strlen(parent),i=0;
    if(!leaf[0] || leaf[0]=='.') return -215;
    while(i<64 && leaf[i]) {
        unsigned char c=(unsigned char)leaf[i++];
        if(!((c>='a'&&c<='z') || (c>='A'&&c<='Z') || (c>='0'&&c<='9') || c=='_' || c=='-' || c=='.')) return -215;
    }
    if(i==64 || n+i+2>256) return -215;
    memcpy(out,parent,n);if(n>1) out[n++]='/';memcpy(out+n,leaf,i+1);return 0;
}
static int rename_file(struct path *p,const struct q9a_rename *r)
{
    char old[256],next[256];FILINFO info;
    if(!(p->mode&Q9A_MODE_DIR)) return -Q9_ERR_BMODE;
    int n=rename_leaf(p->name,r->old_name,old);if(n) return n;
    n=rename_leaf(p->name,r->new_name,next);if(n) return n;
    FRESULT f=f_stat(old,&info);if(f) return error(f);
    if(info.fattrib&AM_DIR) return -Q9_ERR_BMODE;
    /* FatFs refuses overwrite and refuses renaming an open file. */
    return error(f_rename(old,next));
}
static int close_path(unsigned id)
{
    if(id>=32 || !paths[id].used) return -201;
    struct path *p=&paths[id];FRESULT r=p->mode&Q9A_MODE_DIR?f_closedir(&p->object.dir):f_close(&p->object.file);
    /* A failed sync must be reported. No more writes are allowed after a disk
     * error, even if the caller retries through another open path. */
    p->used=0;return error(r);
}
static int next_record(struct path *p)
{
    FILINFO info;FRESULT r=f_readdir(&p->object.dir,&info);
    if(r) return error(r);
    if(!info.fname[0]) return 0;
    if(++p->index>0xffffff) return -217;
    const char *name=info.fname;unsigned n=0;
    while(name[n] && (unsigned char)name[n]>=32 && (unsigned char)name[n]<127 && n<29) n++;
    if(name[n]) { name=info.altname;n=(unsigned)strlen(name); }
    if(!n || n>29) return -215;
    q9_directory_record(p->record,name,n,p->index);
    return 1;
}
static int read_path(struct path *p,void *data,unsigned count,int line)
{
    if(!(p->mode&5)) return -Q9_ERR_BMODE;
    unsigned char *out=data;unsigned used=0;
    if(p->mode&Q9A_MODE_DIR) {
        if(line) return -Q9_ERR_BMODE;
        while(used<count) {
            if(!(p->position%32)) { int n=next_record(p);if(n<=0) return used?(int)used:n; }
            out[used++]=p->record[p->position++%32];
        }
        return (int)used;
    }
    if(!line) { UINT got=0;FRESULT r=f_read(&p->object.file,out,count,&got);return r?error(r):(int)got; }
    while(used<count) {
        UINT got;FRESULT r=f_read(&p->object.file,out+used,1,&got);
        if(r) return error(r);if(!got) break;
        if(out[used++]==13) break;
    }
    return (int)used;
}
static int seek_path(struct path *p,uint32_t position)
{
    if(!(p->mode&Q9A_MODE_DIR)) {
        /* Ordinary seek does not resize or allocate. Write fills any gap. */
        p->position=position; /* logical position may be beyond EOF */
        FRESULT r=f_lseek(&p->object.file,position>f_size(&p->object.file)?f_size(&p->object.file):position);
        return error(r);
    }
    if(position%32) return -225;
    FRESULT r=f_readdir(&p->object.dir,0);if(r) return error(r);
    p->position=p->index=0;
    while(p->position<position) { int n=next_record(p);if(n<=0) return n<0?n:-225;p->position+=32; }
    return 0;
}
static int dir_info(struct path *p,uint32_t id,FILINFO *info)
{
    if(!(p->mode&Q9A_MODE_DIR) || !id || id>0xffffff) return -225;
    DIR dir;FRESULT r=f_opendir(&dir,p->name);if(r) return error(r);
    do { r=f_readdir(&dir,info);if(r || !info->fname[0]) break; } while(--id);
    FRESULT closed=f_closedir(&dir);
    return r?error(r):closed?error(closed):info->fname[0]?0:-216;
}
static int run(struct q9a_rfm_job *j)
{
    int n=mount_volume();if(n) return n;
    if(j->operation==Q9R_OPEN) return open_path(j->path,j->name,j->mode,j->permissions,j->initial_size);
    if(j->operation==Q9R_CLOSE_MASK) {
        int result=0;for(unsigned i=0;i<32;i++) if((j->value&(1U<<i)) && paths[i].used) { n=close_path(i);if(n) result=n; }return result;
    }
    if(j->operation==Q9R_REMOVE || j->operation==Q9R_MKDIR) {
        if(!(config.mode&2)) return -214;
        char name[256];n=pathname(j->name,name);if(n) return n;
        if(!name[1]) return -214;
#ifdef Q9_FAT_ROOT
        if(same_name(name,Q9_FAT_ROOT)) return -214;
#endif
        if(j->operation==Q9R_MKDIR) return error(f_mkdir(name));
        FILINFO info;FRESULT r=f_stat(name,&info);if(r) return error(r);
        if(!!(info.fattrib&AM_DIR)!=!!(j->mode&Q9A_MODE_DIR)) return -Q9_ERR_BMODE;
        return error(f_unlink(name));
    }
    if(j->path>=32 || !paths[j->path].used) return -201;
    struct path *p=&paths[j->path];FILINFO info;
    switch(j->operation) {
    case Q9R_CLOSE:return close_path(j->path);
    case Q9R_READ:case Q9R_READLN:
        if(!(p->mode&Q9A_MODE_DIR) && p->position>f_size(&p->object.file)) return 0;
        n=read_path(p,j->data,j->count,j->operation==Q9R_READLN);
        if(!(p->mode&Q9A_MODE_DIR) && n>=0) p->position=(uint32_t)f_tell(&p->object.file);
        return n;
    case Q9R_WRITE:case Q9R_WRITLN: {
        if(!(p->mode&2) || (p->mode&Q9A_MODE_DIR) || !(config.mode&2)) return -Q9_ERR_BMODE;
        if(!j->count) return 0;
        unsigned count=j->count;
        if(j->operation==Q9R_WRITLN) for(unsigned i=0;i<count;i++) if(j->data[i]==13) { count=i+1;break; }
        if(count>UINT32_MAX-p->position) return -217;
        FRESULT r=f_lseek(&p->object.file,p->position);
        if(r) return error(r);if(f_tell(&p->object.file)!=p->position) return -248;
        UINT written;r=f_write(&p->object.file,j->data,count,&written);
        p->position=(uint32_t)f_tell(&p->object.file);
        if(!r) r=f_sync(&p->object.file);
        return r?error(r):written?(int)written:-248;
    }
    case Q9R_SEEK:return seek_path(p,j->argument);
    case Q9R_STATUS:
        if (j->argument == Q9A_SS_BLOCK_REPORT) {
            if (!j->data || j->count != sizeof(struct q9_block_report)) return -225;
            memset(j->data, 0, j->count);
            return (int)q9a_driver_call(&config.block, Q9D_BLOCK_REPORT,
                                        (uintptr_t)j->data, j->count);
        }
        if (j->argument == Q9A_SS_SPACE || j->argument == Q9A_SS_SPACE_STEP ||
            j->argument == Q9A_SS_SPACE_CACHED) {
            FATFS *fs;
            DWORD available;
            if (j->count != sizeof(struct q9_volume_space)) return -225;
            if (j->argument == Q9A_SS_SPACE_CACHED && volume.free_clst > volume.n_fatent-2)
                return -Q9_ERR_EAGAIN;
            if (j->argument == Q9A_SS_SPACE_STEP) {
                int rc=space_step();
                if (rc) return rc;
            }
            FRESULT rc = f_getfree("", &available, &fs);
            if (rc) return error(rc);
            struct q9_volume_space space = {fs->n_fatent - 2, available, fs->csize * FF_MIN_SS};
            memcpy(j->data, &space, sizeof space);
            return 0;
        }
        if(j->argument==5) { j->value=p->position;return 0; }
        if(j->argument==6) { j->value=0;return 0; }
        if(j->argument!=2) return -208;
        if(!(p->mode&Q9A_MODE_DIR)) { j->value=(uint32_t)f_size(&p->object.file);return 0; }
        { DIR dir;FRESULT r=f_opendir(&dir,p->name);if(r) return error(r);j->value=0;
          while(!(r=f_readdir(&dir,&info)) && info.fname[0]) j->value+=32;
          FRESULT closed=f_closedir(&dir);return error(r?r:closed); }
    case Q9R_DESCRIPTOR:case Q9R_INFO: {
        if(j->count>256) return -225;
        n=j->operation==Q9R_INFO?dir_info(p,j->argument,&info):fd_info(p,&info);if(n) return n;
        unsigned char fd[256];descriptor(&info,fd);memcpy(j->data,fd,j->count);return 0;
    }
    case Q9R_SETSTAT:
        if(!(config.mode&2)) return -214;
        if(j->argument==Q9A_SS_RENAME) {
            if(j->count!=sizeof(struct q9a_rename)) return -225;
            return rename_file(p,(const struct q9a_rename *)j->data);
        }
        if(j->argument==Q9A_SS_FILE_TIME) {
            struct q9a_file_time t;
            if(j->count!=sizeof t) return -225;
            memcpy(&t,j->data,sizeof t);
            if(t.year<1980 || t.year>2107 || !t.month || t.month>12 || !t.day || t.day>31 ||
               t.hour>23 || t.minute>59 || t.second>59) return -225;
            info.fdate=(WORD)((t.year-1980)<<9|t.month<<5|t.day);
            info.ftime=(WORD)(t.hour<<11|t.minute<<5|t.second/2);
            return error(f_utime(p->name,&info));
        }
        if(j->argument==Q9A_SS_ATTR) {
            if(j->value&~0x8777U) return -Q9_ERR_BMODE;
            return error(f_chmod(p->name,j->value&0x222?0:AM_RDO,AM_RDO));
        }
        if(j->argument!=Q9A_SS_SIZE) return -208;
        if(!(p->mode&2) || (p->mode&Q9A_MODE_DIR)) return -Q9_ERR_BMODE;
        { FRESULT r=f_lseek(&p->object.file,j->value);
          if(!r && f_tell(&p->object.file)!=j->value) return -248;
          if(!r) r=f_truncate(&p->object.file);
          if(!r) r=f_sync(&p->object.file);
          if(!r) r=f_lseek(&p->object.file,p->position>j->value?j->value:p->position);
          return error(r); }
    default:return -208;
    }
}
int64_t q9a_driver_dispatch(void *data,uint64_t operation,uintptr_t a,uintptr_t b)
{
    (void)data;
    if(operation==Q9D_START) {
        if(configured || !a || b!=sizeof(config)) return -1;
        const struct q9_block_manager_config *c=(const struct q9_block_manager_config *)a;
        if(c->abi!=Q9_BLOCK_MANAGER_ABI || c->partition<1 || (c->partition>4 && c->partition!=Q9_BLOCK_MANAGER_VOLUME) || !c->mode || c->mode>3 ||
           c->device[0]!='/' || !c->block.entry) return -1;
        unsigned i;for(i=1;i<33 && c->device[i];i++)
            if((c->device[i]<'a'||c->device[i]>'z') && (i==1 || c->device[i]<'0' || c->device[i]>'9')) return -1;
        if(i<2 || i==33) return -1;
        config=*c;configured=1;return 0;
    }
    if(operation==Q9D_FILE_JOB) {
        if(!a || b!=sizeof(struct q9a_rfm_job)) return -1;
        struct q9a_rfm_job *j=(struct q9a_rfm_job *)a;
        if(j->count>4096 || (j->count && (!j->data || j->data_size<j->count))) j->result=-225;
        else j->result=run(j);
        j->done=1;return 0;
    }
    return -1;
}
