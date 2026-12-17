#include "probe.h"
#include "trial.h"
#include "q9private_line.h"
#ifdef Q9_HOST_WPA
#include "supplicant.h"
#include "../../scf/bcmrng/rng200.h"
#endif
static struct q9a_driver_instance transport;
static struct q9_sd *clock_host;
#ifdef Q9_HOST_WPA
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
static int join_trial(struct pi400_station *station,void *scratch)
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
    say("Wi-Fi: joining\r\n");
    if(brcm_join(&station->boot,&join)) {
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
int pi400_trial(struct pi400_station *station,const struct q9a_driver_services *services,
                const struct radio_trial *t)
{
    struct q9a_driver_services local=*services;
    local.diagnostic=q9_pi_put;
    transport=t->transport;
    clock_host=&station->host;
    struct q9_firmware_source src={read_file,t->scratch,t->capacity};
    int rc=q9_pi400_wifi_probe(&local,station,&src);
    (void)q9a_driver_call(&transport,Q9D_TX_FLUSH,rc!=0,0);
    if(!rc && t->join) rc=join_trial(station,t->scratch);
    if(rc || !t->join) {
        if(station->ready) (void)q9_pi400_radio_off(services);
        station->ready=0;
    }
    q9_clear_private(&station->scan,sizeof station->scan);
    transport=(struct q9a_driver_instance){0};
    clock_host=0;
    return rc;
}
