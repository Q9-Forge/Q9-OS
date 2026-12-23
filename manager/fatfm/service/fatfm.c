/* Service-block translation. The filesystem and file jobs are shared with native Q9. */
#include "../../../include/q9errno.h"
#include "q9rbfdrv.h"
#ifdef Q9_INSTALL_MEDIA
#include "q9_install.h"
#endif
#include "q9fman_32.h"
#include "q9iosvc_32.h"
#include "q9endian.h"
#include "../../../ioman/core/paths.h"
#include "../fatfm.c"

extern uint32_t fat_initcall(void *, void *);
static struct q9_volume_id identity;
static Q9_DevList *device;
static uint8_t work[4096];
struct fat_path {
    Q9_PathCom com;
    unsigned slot, control;
};

static unsigned attach_volume(Q9_DevList *dev)
{
    if (dev->intended_users>1) return 0;
    if (device || !dev->drv_module || !dev->drv_static || dev->pd_size<sizeof(struct fat_path)) return Q9_ERR_BMODE;
    Q9_RawDispatch *ops=dev->drv_static;
    void *state=(void *)dev->drv_globals;
    if (!ops->base.magic) {
        unsigned err=fat_initcall((uint8_t *)dev->drv_module+dev->drv_module->exec,state);
        if (err) return err;
    }
    if (ops->base.magic!=Q9_RAWDRV_MAGIC || !ops->volume) return 208;
    unsigned err=ops->base.init(state,dev);
    if (err) return err;
    struct q9_block_manager_config c={.abi=Q9_BLOCK_MANAGER_ABI,.partition=Q9_BLOCK_MANAGER_VOLUME,.mode=3};
    const char *name=(const char *)dev->desc_module+dev->desc_module->name;
    c.device[0]='/';
    for (unsigned i=0;i<31 && name[i];i++) c.device[i+1]=name[i];
    err=ops->volume(state,&c.block,&identity);
    if (!err && q9a_driver_dispatch(0,Q9D_START,(uintptr_t)&c,sizeof(c))) err=225;
    if (err) ops->base.term(state,dev);
    else device=dev;
    return err;
}

static unsigned control(struct fat_path *pd, unsigned op, uint8_t *b)
{
    if (op==Q9_FM_CLOSE) return 0;
    if (op==Q9_FM_GETSTAT && q9_getle16(b,Q9_IO_GETSTAT_CODE)==Q9_SS_VOLUME_ID) {
        void *out=(void *)q9_getle32(b,Q9_IO_GETSTAT_PARAM);
        if (!out) return 225;
        memcpy(out,&identity,sizeof(identity));
        return 0;
    }
#ifdef Q9_INSTALL_MEDIA
    if (op==Q9_FM_SETSTAT && q9_getle16(b,Q9_IO_SETSTAT_CODE)==Q9_SS_BOOT_SWITCH) {
        const struct q9_boot_switch *r=(void *)q9_getle32(b,Q9_IO_SETSTAT_PARAM);
        if (!r || pd->com.owner.value || pd->com.mode!=2 || device->use_count!=1 ||
            pd->com.open_count!=1 || broken || memcmp(&identity,&r->id,sizeof(identity)))
            return Q9_ERR_BMODE;
        return q9a_driver_call(&config.block,Q9D_CONTROL,(uintptr_t)r,sizeof(*r)) ? 245 : 0;
    }
#endif
    if (op!=Q9_FM_SETSTAT || q9_getle16(b,Q9_IO_SETSTAT_CODE)!=Q9_SS_FORMAT_Q9 ||
        pd->com.owner.value || pd->com.mode!=2 || device->use_count!=1 ||
        pd->com.open_count!=1 || mounted || broken) return Q9_ERR_BMODE;
    const void *arg=(void *)q9_getle32(b,Q9_IO_SETSTAT_PARAM);
    if (!arg || memcmp(arg,&identity,sizeof(identity))) return 225;
    struct q9a_block_info info;
    if (q9a_driver_call(&config.block,Q9D_BLOCK_INFO,(uintptr_t)&info,sizeof(info)) ||
        info.read_only || info.sector_size!=512 || info.sectors>UINT32_MAX ||
        info.sectors<131072) return 249;
    if (block(Q9D_BLOCK_READ,0,work)) return 244;
    /* Never reformat a signed volume or overwrite an ext superblock. */
    if (work[510]==85 && work[511]==170) return 218;
    if (block(Q9D_BLOCK_READ,2,work)) return 244;
    if (work[56]==0x53 && work[57]==0xef) return 218;
    partition_start=0;
    partition_sectors=(uint32_t)info.sectors;
    MKFS_PARM opts={.fmt=FM_FAT32|FM_SFD,.n_fat=2,.au_size=info.sectors>=16777216 ? 32768 : 0};
    FRESULT r=f_mkfs("",&opts,work,sizeof(work));
    if (r) return (unsigned)-error(r);
    if (disk_ioctl(0,CTRL_SYNC,0)!=RES_OK) return 244;
    return (unsigned)-mount_volume();
}

static unsigned status_job(struct q9a_rfm_job *j, uint8_t *b, int set)
{
    unsigned code=q9_getle16(b,set?Q9_IO_SETSTAT_CODE:Q9_IO_GETSTAT_CODE);
    uint8_t *p=(void *)q9_getle32(b,set?Q9_IO_SETSTAT_PARAM:Q9_IO_GETSTAT_PARAM);
    if (!p && (set || code!=6)) return 225;
#ifdef Q9_INSTALL_MEDIA
    if (!set && code==Q9_SS_FILE_RUN) {
        struct q9_file_run *r=(void *)p;
        struct path *path=&paths[j->path];
        FIL *f=&path->object.file;
        if (!path->used || path->mode!=1 || r->offset>=f_size(f)/512 ||
            f_lseek(f,(FSIZE_t)r->offset*512+1)!=FR_OK || f->clust<2 ||
            f->clust>=volume.n_fatent) return 225;
        unsigned skip=r->offset%volume.csize;
        r->sector=volume.database+(f->clust-2)*volume.csize+skip;
        r->count=volume.csize-skip;
        return 0;
    }
#endif
    j->argument=code;
    if (set) {
        j->operation=Q9R_SETSTAT;
        if (code==Q9A_SS_RENAME) { j->data=p; j->count=sizeof(struct q9a_rename); }
        else if (code==2 || code==Q9A_SS_ATTR) j->value=q9_getle32(p,0);
        else return 208;
    } else if (code == Q9A_SS_SPACE || code == Q9A_SS_SPACE_STEP || code == Q9A_SS_SPACE_CACHED) {
        j->operation = Q9R_STATUS;
        j->data = p;
        j->count = sizeof(struct q9_volume_space);
        return (unsigned)-run(j);
    } else if (!code) {
        memset(p,0,32);p[0]=Q9_DT_RBF;return 0;
    } else if (code==Q9A_SS_FD || code==Q9A_SS_FDINFO) {
        j->operation=code==Q9A_SS_FD?Q9R_DESCRIPTOR:Q9R_INFO;
        if (code==Q9A_SS_FDINFO) { j->argument=q9_getle32(p,0);p+=4; }
        j->data=p;j->count=256;
    } else {
        j->operation=Q9R_STATUS;
        if (code==6) {
            j->argument=2;
            int n=run(j);
            return n<0?(unsigned)-n:paths[j->path].position>=j->value?211:0;
        }
    }
    int n=run(j);
    if (!n && j->operation==Q9R_STATUS) q9_putle32(p,0,j->value);
    return n<0?(unsigned)-n:0;
}

uint32_t fat_dispatch(void *state, unsigned op, uint8_t *b, void *arg)
{
    (void)state;
    if (op==Q9_FM_ATTACH) return attach_volume(arg);
    if (op==Q9_FM_DETACH) {
        Q9_DevList *dev=arg;
        if (dev->intended_users>1) return 0;
        if (mounted) (void)f_mount(0,"",0);
        Q9_RawDispatch *ops=dev->drv_static;
        return ops->base.term((void *)dev->drv_globals,dev);
    }
    struct fat_path *pd=arg;
    Q9_PathCom *com=&pd->com;
    if (pd->control) return control(pd,op,b);
    struct q9a_rfm_job j={.path=pd->slot,.mode=com->mode};
    char full[256];
    if (op==Q9_FM_OPEN || op==Q9_FM_CREATE || op==Q9_FM_CHGDIR ||
        op==Q9_FM_MAKDIR || op==Q9_FM_DELETE) {
        const char *name=(const char *)com->name;
        unsigned len=strlen(config.device);
        if (op==Q9_FM_OPEN && strlen(name)==len+1 && name[len]=='@' &&
            !memcmp(name,config.device,len)) {
            if (com->mode!=1 && (com->mode!=2 || com->owner.value)) return Q9_ERR_BMODE;
            pd->control=1;
            return 0;
        }
        if (q9_resolve(full,com->dir_path?(const char *)com->dir_path->name:0,name)) return 215;
        j.name=full;
        if (op==Q9_FM_MAKDIR || op==Q9_FM_DELETE) {
            j.operation=op==Q9_FM_MAKDIR?Q9R_MKDIR:Q9R_REMOVE;
        } else {
            for (j.path=0;j.path<32 && paths[j.path].used;j.path++);
            if (j.path==32) return 200;
            pd->slot=j.path;
            j.operation=Q9R_OPEN;
            if (op==Q9_FM_CHGDIR) j.mode=0x81;
            if (op==Q9_FM_CREATE) {
                j.mode|=0x100;
                j.permissions=q9_getle32(b,Q9_IO_CREATE_PERM);
                j.initial_size=q9_getle32(b,Q9_IO_CREATE_INIT_SIZE);
            }
        }
    } else if (op==Q9_FM_CLOSE) {
        if (com->open_count) return 0;
        j.operation=Q9R_CLOSE;
    } else if (op==Q9_FM_DUP) return 0;
    else if (op==Q9_FM_SEEK) {
        j.operation=Q9R_SEEK;
        j.argument=q9_getle32(b,Q9_IO_SEEK_OFFSET);
    } else if (op==Q9_FM_GETSTAT || op==Q9_FM_SETSTAT) {
        return status_job(&j,b,op==Q9_FM_SETSTAT);
    } else {
        if (op==Q9_FM_READ) j.operation=Q9R_READ;
        else if (op==Q9_FM_READLN) j.operation=Q9R_READLN;
        else if (op==Q9_FM_WRITE) j.operation=Q9R_WRITE;
        else if (op==Q9_FM_WRITLN) j.operation=Q9R_WRITLN;
        else return 208;
        j.data=(void *)q9_getle32(b,Q9_IO_READ_BUFFER);
        j.count=q9_getle32(b,Q9_IO_READ_COUNT);
        if (!j.data && j.count) return 225;
        int n=run(&j);
        q9_putle32(b,Q9_IO_READ_COUNT,n>0?(unsigned)n:0);
        return n<0?(unsigned)-n:!n && j.count && op<=Q9_FM_READLN?211:0;
    }
    int n=run(&j);
    return n<0?(unsigned)-n:0;
}
