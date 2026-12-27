#include <string.h>
#include "q9rt.h"
#include "q9help.h"
#include "q9io_abi.h"
#include "q9scf_options.h"
#include "q9private_line.h"
#include "control.h"


static int key(void)
{
    uint8_t c;
    return q9_readkey(0,&c,1)==1 ? (int)c : 27;
}
static void notice(const char *p) { q9_puts(1,p); }
#include "q9wifi_profile.h"
#define PROFILE "/dd/SYS/ESP32.PMK"

static int read_profile(struct q9_wifi_join *j)
{
    int fd=q9_open(PROFILE,Q9_READ);
    if(fd<0) return fd;
    uint8_t frame[Q9_PROFILE_SIZE+1]={0};
    int n=q9_read(fd,frame,Q9_PROFILE_SIZE);
    int extra=n==Q9_PROFILE_SIZE ? q9_read(fd,frame+n,1) : 0;
    q9_close(fd);
    int ok=n==Q9_PROFILE_SIZE && (extra==0 || extra==-Q9_ERR_EOF) &&
           q9_profile_unpack(j,frame,n);
    q9_clear_private(frame,sizeof frame);
    return ok?0:-Q9_ERR_PARAM;
}

static int save_profile(const struct q9_wifi_join *j)
{
    if(!j->binary_pmk || j->key_len!=32) return -1;
    int fd=q9_create(PROFILE,Q9_WRITE,3);
    if(fd<0) return -1;
    uint8_t frame[Q9_PROFILE_SIZE];
    q9_profile_pack(frame,j->ssid,j->ssid_len,j->key);
    int n=q9_write(fd,frame,sizeof frame);
    q9_clear_private(frame,sizeof frame);
    int closed=q9_close(fd);
    struct q9_wifi_join saved={0};
    int ok=n==sizeof frame && !closed && !read_profile(&saved) &&
        saved.ssid_len==j->ssid_len && !memcmp(saved.ssid,j->ssid,j->ssid_len) &&
        !memcmp(saved.key,j->key,32);
    q9_clear_private(&saved,sizeof saved);
    if(!ok) q9_delete(PROFILE,Q9_WRITE);
    return ok?0:-1;
}

static int prompt(struct q9_wifi_join *j)
{
    struct q9a_scf_path_options saved,opt;
    if(q9_getstat(0,Q9A_SS_SCFOPT,&saved)) return -1;
    opt=saved;
    opt.pd_echo=opt.pd_intr=opt.pd_quit=0;
    if(q9_setstat(0,Q9A_SS_SCFOPT,&opt)) return -1;
    q9_putln(1,"SSID (hidden)");
    int n=q9_private_line(j->ssid,1,sizeof j->ssid,key,notice);
    if(n>0) {
        j->ssid_len=n;
        q9_putln(1,"WPA2 passphrase (hidden)");
        n=q9_private_line(j->key,8,sizeof j->key,key,notice);
    }
    if(q9_setstat(0,Q9A_SS_SCFOPT,&saved) || n<0) return -1;
    j->key_len=n;
    return q9_radio_derive(j);
}
static int arg(const Q9X_ForkParam *fp,const char *word)
{
    unsigned i=0,n=fp && fp->params ? fp->param_size:0;
    while(*word) {
        if(i>=n || fp->params[i++]!=*word++) return 0;
    }
    return i==n || !fp->params[i] || fp->params[i]=='\r';
}
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    (void)state;
    int automatic=arg(fp,"auto"),save=arg(fp,"save"),off=arg(fp,"off");
    if(!automatic && !save && !off && !arg(fp,"")) {
        q9_putln(1,"Usage: wifijoin [save|auto|off]");
        return fp && q9_help_requested(fp->params,fp->param_size)?0:Q9_ERR_PARAM;
    }
    struct q9a_driver_instance dev;
    if(q9_radio_acquire(&dev)) return Q9_ERR_NOTRDY;
    struct q9_wifi_join j={0};
    struct q9_radio_stats info;
    q9_radio_stats(&info);
    int rc=Q9_ERR_NOTRDY;
    if(off) {
        if(!q9a_driver_call(&dev,Q9D_STOP,0,0)) rc=0;
        goto out;
    }
    if(info.online) { q9_putln(1,"netip already up");rc=0;goto out; }
    int loaded=read_profile(&j);
    if(loaded && loaded!=-Q9_ERR_PNNF) { q9_putln(2,"Invalid Wi-Fi profile");goto out; }
    if(!loaded && save) { q9_putln(2,"Profile exists. Remove " PROFILE " to replace.");goto out; }
    if(loaded && automatic) { rc=0;goto out; }
    if(loaded) {
        int n=q9a_driver_call(&dev,Q9D_PROBE,0,0);
        if(n<0) goto out;
        q9_puts(1,"Access points found: ");q9_putu32(1,n);q9_putln(1,"");
        if(prompt(&j)) { q9_putln(1,"Join cancelled or unavailable");goto out; }
    }
    if(q9a_driver_call(&dev,Q9D_CONTROL,(uintptr_t)&j,sizeof j)) goto out;
    if(automatic) { rc=0;goto out; }
    int associated=0;
    for(unsigned i=0;i<1500;i++) {
        if(!associated && q9a_driver_call(&dev,Q9D_CONNECTED,0,0)==1) {
            associated=1;
            q9_putln(1,"Associated");
        }
        q9_radio_stats(&info);
        if(info.online) {
            q9_putln(1,"DHCP OK");
            if(save) {
                if(save_profile(&j)) { q9_putln(2,"Profile write failed");goto out; }
                q9_putln(1,"Profile verified");
            }
            rc=0;
            break;
        }
        q9_sleep(2);
    }
    if(rc) {
        q9_putln(2,"Join timeout");
        q9a_driver_call(&dev,Q9D_STOP,0,0);
    }
out:
    q9_clear_private(&j,sizeof j);
    q9_radio_release(&dev);
    return rc;
}
