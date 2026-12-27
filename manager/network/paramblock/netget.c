/* Install one explicitly selected, independently pinned resident module.
 * All paths are local constants. Received bytes are never executed here. */
#include "q9help.h"
#include "fetch.h"
#include "install_file.h"
#include "q9k_module.h"
#include "q9sha256.h"

#define ROOT "/dd/MODULES"
#define LEAF (sizeof ROOT)
static uint8_t image[65536];

static int valid(const char *name,unsigned type,unsigned size)
{
    Q9X_ModuleInfo info;
    return size>=Q9A_MODULE_HEADER+4 && !(size&3) &&
        q9_boot_module(image,size,Q9X_MODULE_SYNC)==size &&
        Q9X_ValidateModule(image,size,&info)==Q9X_MODULE_OK &&
        info.type==type && info.language==1 && info.exec_offset && !(info.exec_offset&3) &&
        q9_strlen(name)+1<=size-info.name_offset &&
        equal(name,image+info.name_offset,q9_strlen(name)+1);
}
static int read_module(const char *path,unsigned type,const char *name,uint8_t *digest)
{
    int fd=q9_open(path,Q9_READ);
    if(fd<0) return fd;
    uint32_t size=0;
    int ok=!q9_getstat(fd,Q9A_SS_SIZE,&size) && size && size<=sizeof image &&
        q9_read(fd,image,size)==(int)size;
    if(q9_close(fd) || !ok || !valid(name,type,size)) return -Q9_ERR_BMID;
    q9_sha256(image,size,digest);
    return 0;
}
static int install(int dir,const char *path,const char *temp,const char *backup,unsigned type)
{
    const char *name=path+LEAF;
    uint8_t pin[32],digest[32],b[Q9_NET_CAP];
    uint32_t ip=0;
    if(q9_query(Q9_MODULE_DIGEST,&ip,0,pin,0,sizeof pin)!=32 || !ip) {
        q9_putln(2,"No module paired. Check the serial sender.");return Q9_ERR_NOTRDY;
    }
    if(read_module(path,type,name,digest)) {
        q9_putln(2,"Cannot verify current module");return Q9_ERR_BMID;
    }
    if(equal(digest,pin,32)) { q9_putln(1,"Already installed");return 0; }
    if(!fetch(ip,b,0,Q9A_MODULE_HEADER)) return Q9_ERR_NOTRDY;
    unsigned size=q9a_read32(b+8);
    if(size<Q9A_MODULE_HEADER+4 || size>sizeof image) return Q9_ERR_BMID;
    memcpy(image,b+4,Q9A_MODULE_HEADER);
    for(unsigned at=Q9A_MODULE_HEADER;at<size;) {
        unsigned count=size-at;
        if(count>sizeof b-4) count=sizeof b-4;
        if(!fetch(ip,b,at,count)) return Q9_ERR_NOTRDY;
        memcpy(image+at,b+4,count);
        at+=count;
    }
    q9_sha256(image,size,digest);
    if(!equal(digest,pin,32)) {
        q9_putln(2,"SHA-256 mismatch");return Q9_ERR_BMCRC;
    }
    if(!valid(name,type,size)) {
        q9_putln(2,"Wrong or damaged module");return Q9_ERR_BMID;
    }
    int staged=stage_file(temp,image,size);
    if(staged) return staged;
    if(read_module(temp,type,name,digest) || !equal(pin,digest,32)) {
        remove_file(temp);
        q9_putln(2,"Staging verification failed");return Q9_ERR_BMCRC;
    }
    int rc=q9_publish_staged(dir,1,name,temp+LEAF,backup+LEAF,path,backup,remove_file,move);
    if(rc) {
        if(rc==-2) q9_putln(2,"Restore .old before reboot");
        else { remove_file(temp);q9_putln(2,"Publish failed. Original retained."); }
        return Q9_ERR_NOTRDY;
    }
    if(read_module(path,type,name,digest) || !equal(pin,digest,32)) {
        if(move(dir,name,temp+LEAF) || move(dir,backup+LEAF,name))
            q9_putln(2,"Restore .old before reboot");
        else { remove_file(temp);q9_putln(2,"Original restored"); }
        return Q9_ERR_BMCRC;
    }
    q9_puts(1,"Installed ");q9_puts(1,path);
    q9_puts(1," edition ");q9_putu32(1,q9a_read16(image+22));
    q9_putln(1,". SHA-256 verified. Reboot to activate.");
    return 0;
}

int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    if (fp && q9_help_requested(fp->params, fp->param_size)) {
        q9_putln(1, "Usage: netget netip | wifipi");
        return 0;
    }
    (void)state;
    if(!fp || fp->owner || !fp->params) return Q9_ERR_PARAM;
    unsigned n=0;
    while(n<fp->param_size && fp->params[n] && fp->params[n]!='\r') n++;
    int net=n==5 && equal(fp->params,"netip",5);
    if(!net && !(n==6 && equal(fp->params,"wifipi",6))) {
        q9_putln(2,"Usage: netget netip | wifipi");return Q9_ERR_PARAM;
    }
    int dir=q9_open(ROOT,Q9_DIR|Q9_READ);
    if(dir<0) return -dir;
    int rc=net?install(dir,ROOT "/netip",ROOT "/netip.new",ROOT "/netip.old",Q9X_MT_SYSTEM):
        install(dir,ROOT "/wifipi",ROOT "/wifipi.new",ROOT "/wifipi.old",Q9X_MT_DRIVER);
    int closed=q9_close(dir);
    return rc?rc:-closed;
}
