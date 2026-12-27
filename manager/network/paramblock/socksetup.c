/* Trusted serial RAM bundle. Validate the contiguous group and installed
 * base before changing any file, then publish the base last. */
#include "q9help.h"
#include "net_install.h"
#define COMPONENT(dir,name,kind) +1
enum { SETUP_FILES=0 Q9_NET_COMPONENTS(COMPONENT) };
#undef COMPONENT

int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    if (fp && q9_help_requested(fp->params, fp->param_size)) {
        q9_putln(1, "Usage: socksetup");
        return 0;
    }
    (void)state;
    if(!fp || fp->owner || !fp->mod_head || (fp->param_size &&
       (!fp->params || (fp->params[0] && fp->params[0]!='\r')))) return Q9_ERR_PARAM;
    const void *kernel,*first;
    int rc=q9_link("kernel",0xc01,&kernel);
    if(rc) return -rc;
    rc=q9_link("netip",0xc01,&first);
    if(rc) { q9_unlink(kernel);return -rc; }
    uintptr_t size=(uintptr_t)first-(uintptr_t)kernel;
    uintptr_t total=(uintptr_t)fp->mod_head-(uintptr_t)kernel;
    int old=read_installed("/dd/q9boot");
    rc=Q9_ERR_BMID;
    if(total>Q9_BOOT_LIMIT || size>=total || old<=0 ||
       !layout(kernel,size,verify_buffer,old,1)) goto done;
    for(int publish=0;publish<=1;publish++) {
        const uint8_t *p=first;
        unsigned left=total-size;
        for(unsigned i=0;i<SETUP_FILES;i++) {
            const struct destination *d=&targets[i];
            unsigned n=q9_boot_module(p,left,Q9X_MODULE_SYNC);
            if(!n || (n&3) || !named(p,n,d->leaf,d->type)) goto done;
            if(publish) {
                int status=install_target(d,p,n,1);
                if(status) { q9_putln(2,d->path);rc=status;goto done; }
            }
            p+=n;left-=n;
        }
        if(left) goto done;
    }
    rc=install_target(&targets[COUNT(targets)-1],kernel,size,1);
    if(!rc) q9_putln(1,"Verified socket base, modules and commands");
done:
    if(rc) q9_putln(2,"Setup incomplete. Check boot slots before reboot.");
    q9_unlink(first);q9_unlink(kernel);
    return rc;
}
