/* One-time provisioning from a trusted RAM boot. The loader validates
 * [kernel ... q9sh][netget][netsetup] as a single contiguous group.
 * Publish only the base prefix and the netget command, never netsetup. */
#include "q9help.h"
#include "install_file.h"

#define CMD "/dd/CMDS/netget"
#define BASE "/dd/" Q9_BOOT_PRIMARY
#define STAGE "/dd/" Q9_BOOT_STAGE
#define BACKUP "/dd/" Q9_BOOT_BACKUP

static uint8_t scratch[Q9_BOOT_LIMIT];

static int read_file(const char *path)
{
    int fd=q9_open(path,Q9_READ);
    if(fd<0) return fd;
    uint32_t size=0,done=0;
    int ok=!q9_getstat(fd,Q9A_SS_SIZE,&size) && size && size<=sizeof scratch;
    while(ok && done<size) {
        unsigned n=size-done;
        if(n>16384) n=16384;
        ok=q9_read(fd,scratch+done,n)==(int)n;
        done+=n;
    }
    return q9_close(fd) || !ok ? -Q9_ERR_NOTRDY : (int)size;
}
static int matches(const char *path,const uint8_t *src,unsigned size)
{
    return read_file(path)==(int)size && equal(src,scratch,size);
}

/* Restrict provisioning to the same platform and module layout. */
static int compatible(const uint8_t *src,unsigned size,unsigned old_size)
{
    const uint8_t *old=scratch;
    unsigned count=0;
    while(size && old_size) {
        unsigned a=q9_boot_module(src,size,Q9X_MODULE_SYNC);
        unsigned b=q9_boot_module(old,old_size,Q9X_MODULE_SYNC);
        if(!a || !b || (a&3) || (b&3) || (!count && !q9_boot_kernel(src)) ||
           !q9_boot_same_module(src,old)) return 0;
        count++;
        src+=a;size-=a;
        old+=b;old_size-=b;
    }
    return count && !size && !old_size;
}

static int provision(const uint8_t *kernel,const uint8_t *cmd,const void *self)
{
    uintptr_t size=(uintptr_t)cmd-(uintptr_t)kernel;
    uintptr_t len=(uintptr_t)self-(uintptr_t)cmd;
    if(!size || size>Q9_BOOT_LIMIT || !len || len>Q9_BOOT_LIMIT-size ||
       q9_boot_module(cmd,len,Q9X_MODULE_SYNC)!=len || q9a_read16(cmd+18)!=0x101 ||
       q9a_read32(cmd+12)>len-7 || !equal(cmd+q9a_read32(cmd+12),"netget",7))
        return Q9_ERR_BMID;
    int old=read_file(BASE);
    if(old<=0 || !compatible(kernel,size,old)) {
        q9_putln(2,"Incompatible SD bootfile");return Q9_ERR_BMID;
    }
    int same=old==(int)size && equal(kernel,scratch,size);
    int installed=read_file(CMD);
    if(installed==-Q9_ERR_PNNF) {
        int dir=q9_open("/dd/CMDS",Q9_DIR|Q9_READ);
        if(dir<0) return -dir;
        int rc=stage_file(CMD ".new",cmd,len);
        if(!rc && (!matches(CMD ".new",cmd,len) || move(dir,"netget.new","netget"))) {
            remove_file(CMD ".new");
            rc=Q9_ERR_NOTRDY;
        }
        int closed=q9_close(dir);
        if(rc || closed) return rc?rc:-closed;
    } else if(installed!=(int)len || !equal(cmd,scratch,len)) {
        q9_putln(2,"Existing netget differs. Setup stopped.");return Q9_ERR_CEF;
    }
    if(!matches(CMD,cmd,len)) return Q9_ERR_BMCRC;
    q9_putln(1,"Verified /dd/CMDS/netget");
    if(same) { q9_putln(1,"Base already installed");return 0; }
    int dir=q9_open("/dd",Q9_DIR|Q9_READ);
    if(dir<0) return -dir;
    /* A write crossing multiple linked modules is not one user buffer.
     * Submit the validated prefix from our own process storage. */
    memcpy(scratch,kernel,size);
    int rc=stage_file(STAGE,scratch,size);
    if(rc) q9_putln(2,"Bootfile staging failed");
    if(!rc) {
        if(!matches(STAGE,kernel,size)) {
            remove_file(STAGE);
            rc=Q9_ERR_BMCRC;
        } else {
            int result=q9_boot_publish(dir,1,BASE,BACKUP,remove_file,move);
            if(result) {
                q9_putln(2,"Bootfile rename failed");
                if(result==-2) q9_putln(2,"Restore q9boot.old before reboot");
                else remove_file(STAGE);
                rc=Q9_ERR_NOTRDY;
            } else if(!matches(BASE,kernel,size)) {
                if(move(dir,Q9_BOOT_PRIMARY,Q9_BOOT_STAGE) ||
                   move(dir,Q9_BOOT_BACKUP,Q9_BOOT_PRIMARY))
                    q9_putln(2,"Restore q9boot.old before reboot");
                else q9_putln(2,"Original restored");
                rc=Q9_ERR_BMCRC;
            }
        }
    }
    int closed=q9_close(dir);
    if(rc || closed) return rc?rc:-closed;
    q9_putln(1,"Verified /dd/q9boot. Previous base saved as q9boot.old.");
    q9_putln(1,"Setup complete. Reboot to activate.");
    return 0;
}

int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    if (fp && q9_help_requested(fp->params, fp->param_size)) {
        q9_putln(1, "Usage: netsetup");
        return 0;
    }
    (void)state;
    if(!fp || fp->owner || !fp->mod_head || (fp->param_size &&
       (!fp->params || (fp->params[0] && fp->params[0]!='\r')))) return Q9_ERR_PARAM;
    const void *kernel,*cmd;
    int rc=q9_link("kernel",0x0c01,&kernel);
    if(rc) return -rc;
    rc=q9_link("netget",0x0101,&cmd);
    if(!rc) {
        rc=provision(kernel,cmd,fp->mod_head);
        q9_unlink(cmd);
    } else rc=-rc;
    q9_unlink(kernel);
    return rc;
}
