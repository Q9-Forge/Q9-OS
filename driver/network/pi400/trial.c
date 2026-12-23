#include "probe.h"
#include "trial.h"
#include "q9errno.h"
#include "q9wifi_profile.h"
#include "q9private_line.h"
#ifdef Q9_HOST_WPA
#include "supplicant.h"
#include "../../scf/bcmrng/rng200.h"
#endif
static struct q9a_driver_instance transport;
#ifdef Q9_HOST_WPA
static struct q9_sd *clock_host;
static uint32_t q9_pi_millis(void) { return clock_host->io.millis(clock_host->io.context); }
#endif
static void q9_pi_put(unsigned char c) { (void)q9a_driver_call(&transport,Q9D_WRITE,c,0); }
static void say(const char *p) { while(*p) q9_pi_put(*p++); }
static unsigned read_file(const char *name,void *dst,unsigned capacity)
{
    struct trial_read req={name,dst,capacity};
    int64_t n=q9a_driver_call(&transport,Q9D_RX_READ,(uintptr_t)&req,sizeof req);
    return n>0 && n<=capacity?(unsigned)n:0;
}
static int local_key(void)
{
    return (int)q9a_driver_call(&transport,Q9D_READ,0,0);
}
static int join_trial(struct pi400_station *station,void *scratch,uint8_t *profile,int enroll)
{
    struct q9_wifi_join join={0};
    int n;
    (void)scratch;
#ifdef Q9_HOST_WPA
    /* The firmware buffer is free after CLM upload. */
    struct q9_wpa *wpa=scratch;
    if(rng200_read((void *)(uintptr_t)0xfe104000,q9_pi_millis,wpa->snonce,32)) {
        say("Wi-Fi: RNG unavailable\r\n");return -1;
    }
    station->boot.supplicant=wpa;
#endif
    int setup=brcm_prepare_station(&station->boot);
    if(setup) {
        say("Wi-Fi: failed at ");say(station->boot.stage);
        say(" status ");
        for(unsigned i=8;i;i--) q9_pi_put("0123456789abcdef"[(station->boot.detail>>(4*(i-1)))&15]);
        say("\r\n");
        return -1;
    }
    if(profile && !enroll) {
        if(!q9_profile_unpack(&join,profile,Q9_PROFILE_SIZE) ||
           !brcm_scan_contains(&station->scan,join.ssid,join.ssid_len)) goto cancel;
        say("Wi-Fi: using saved profile\r\n");
        goto authenticate;
    }
    if(enroll) say("Wi-Fi: saving network key to SD after authentication. Esc cancels.\r\n");
    say("Wi-Fi: Pi keyboard only. Esc cancels. Input hidden.\r\n");
    for(;;) {
        say("SSID (hidden)\r\n");
        n=q9_private_line(join.ssid,1,sizeof join.ssid,local_key,say);
        if(n<0) goto cancel;
        join.ssid_len=n;
        if(brcm_scan_contains(&station->scan,join.ssid,n)) break;
        q9_clear_private(&join,sizeof join);
        say("Wi-Fi: no scan match. Try again or press Esc.\r\n");
    }
    say("Wi-Fi: scan match. WPA2 passphrase (hidden, 8-63 ASCII)\r\n");
    n=q9_private_line(join.key,8,sizeof join.key,local_key,say);
    if(n<0) goto cancel;
    join.key_len=n;
authenticate:
    say("Wi-Fi: joining\r\n");
    if(profile && !enroll) {
        int rc=brcm_join_begin(&station->boot,&join);
        return rc==BRCM_PENDING ? -Q9_ERR_EAGAIN : rc;
    }
    if(brcm_join_profile(&station->boot,&join,enroll?profile:NULL)) {
        say("Wi-Fi: failed at ");say(station->boot.stage);say("\r\n");
        return -1;
    }
    say("Wi-Fi: WPA2 authenticated\r\n");

    return 0;
cancel:
    q9_clear_private(&join,sizeof join);
    say("Wi-Fi: cancelled\r\n");
    return -1;
}
/* A privileged scan arms one enrollment or profile join.
 * Keep only the resident keyboard service, never a staging buffer pointer. */
static int armed;
#ifdef Q9_HOST_WPA
static struct q9_wpa profile_state;
#endif
static void finish_trial(struct pi400_station *station,const struct q9a_driver_services *services,int stop)
{
    if(stop) {
        station->boot.joining=station->boot.keyed=station->boot.link=0;
        if(station->ready) (void)q9_pi400_radio_off(services);
        station->ready=0;
    }
    q9_clear_private(&station->scan,sizeof station->scan);
#ifdef Q9_HOST_WPA
    q9_clear_private(&profile_state,sizeof profile_state);
    station->boot.supplicant=NULL;
    clock_host=0;
#endif
    transport=(struct q9a_driver_instance){0};
    armed=0;
}
void pi400_cancel_join(struct pi400_station *station,const struct q9a_driver_services *services)
{
    if(station->boot.joining) finish_trial(station,services,1);
}
int pi400_profile(struct pi400_station *station,const struct q9a_driver_services *services,
                  uint8_t *profile,int enroll)
{
    if(!station->ready) return -1;
#ifdef Q9_HOST_WPA
    int rc;
    if(station->boot.joining) {
        if(enroll) return -1;
        rc=brcm_join_poll(&station->boot);
        if(rc==BRCM_PENDING) return -Q9_ERR_EAGAIN;
    } else {
        if(!armed || station->boot.keyed) return -1;
        armed=0;
        rc=join_trial(station,&profile_state,profile,enroll);
        if(rc==-Q9_ERR_EAGAIN) return rc;
    }
#else
    (void)profile;(void)enroll;
    int rc=-1;
#endif
    finish_trial(station,services,rc!=0);
    return rc;
}
int pi400_trial(struct pi400_station *station,const struct q9a_driver_services *services,
                const struct radio_trial *t)
{
    struct q9a_driver_services local=*services;
    local.diagnostic=q9_pi_put;
    armed=0;
    transport=t->transport;
#ifdef Q9_HOST_WPA
    clock_host=&station->host;
#endif
    struct q9_firmware_source src={read_file,t->scratch,t->capacity};
    int rc=q9_pi400_wifi_probe(&local,station,&src,0);
    (void)q9a_driver_call(&transport,Q9D_TX_FLUSH,rc!=0,0);
    if(!rc && t->join==2) { armed=1;return 0; }
    if(!rc && t->join) rc=join_trial(station,t->scratch,NULL,0);
    finish_trial(station,services,rc || !t->join);
    return rc;
}

#include "q9wifi_files.h"
#include <string.h>
/* Reuse the normal upload scratch in place. NVRAM expansion needs 32 KiB,
 * so keep regulatory data separate until the firmware consumes it. */
static uint8_t image[BRCM_43456_SCRATCH],clm[Q9_43456_CLM_SIZE];
static unsigned staged;
static unsigned staged_read(const char *name,void *dst,unsigned capacity)
{
    (void)name;
    if(dst==image && capacity==sizeof image-32768) return Q9_43456_FW_SIZE;
    if(dst==image+sizeof image-32768 && capacity==32768) return Q9_43456_NV_SIZE;
    if(dst==image && capacity==sizeof image) {
        memcpy(dst,clm,sizeof clm);
        return sizeof clm;
    }
    return 0;
}
static void quiet_probe(unsigned char c) { (void)c; }

int pi400_stage(struct pi400_station *station,const struct q9a_driver_services *services,
                const struct q9_wifi_chunk *c)
{
    unsigned off=c->offset,n=c->length;
    if(station->boot.keyed || !n || n>sizeof c->bytes) return -1;
    struct q9_firmware_source src={staged_read,image,sizeof image};
    if(station->uploading || station->scanning) {
        if(off==Q9_43456_FW_SIZE+Q9_43456_NV_SIZE+sizeof clm-n) {
            int rc;
            if(station->uploading) {
                rc=brcm_start_step(&station->boot,&src);
                if(rc==BRCM_PENDING) return -Q9_ERR_EAGAIN;
                station->uploading=0;
                if(!rc) rc=brcm_control(&station->boot,&src);
                if(!rc) rc=brcm_scan_begin(&station->boot,&station->scan);
                if(!rc) {
                    station->scanning=1;
                    return -Q9_ERR_EAGAIN;
                }
            } else rc=brcm_scan_poll(&station->boot,&station->scan);
            if(rc==BRCM_SCAN_PENDING) return -Q9_ERR_EAGAIN;
            station->scanning=0;
            if(!rc) { station->ready=armed=1;return 0; }
            q9_pi400_radio_off(services);
            finish_trial(station,services,1);
            return rc;
        }
        if(off) return -1;
        station->uploading=station->scanning=0;
        q9_pi400_radio_off(services);
        finish_trial(station,services,1);
    }
    if(!off) { staged=0;armed=0; }
    if(off!=staged) return -1;
    uint8_t *dst=image;
    unsigned end=Q9_43456_FW_SIZE;
    if(off>=end) {
        dst=image+sizeof image-32768;
        off-=end;end=Q9_43456_NV_SIZE;
        if(off>=end) { dst=clm;off-=end;end=sizeof clm; }
    }
    if(off>=end || n>end-off) return -1;
    memcpy(dst+off,c->bytes,n);
    staged+=n;
    if(staged!=Q9_43456_FW_SIZE+Q9_43456_NV_SIZE+sizeof clm) return 0;
    staged=0;
#ifdef Q9_HOST_WPA
    clock_host=&station->host;
#endif
    /* WinMan owns the screen during wifijoin. The boot diagnostic writer
     * bypasses its window buffer. Keep it available for explicit probes. */
    struct q9a_driver_services local=*services;
    local.diagnostic=quiet_probe;
    int rc=q9_pi400_wifi_probe(&local,station,&src,1);
    if(!rc && station->uploading) return -Q9_ERR_EAGAIN;
    if(!rc) armed=1;
    else finish_trial(station,services,1);
    return rc;
}
