#include "probe.h"
#include "trial.h"
#include "q9errno.h"
#include "q9wifi_profile.h"
#include "q9private_line.h"
#include "q9wifi_scan.h"
#include <string.h>
#ifdef Q9_HOST_WPA
#include "supplicant.h"
#include "../../scf/bcmrng/rng200.h"
#endif
static struct q9a_driver_instance transport;
#ifdef Q9_HOST_WPA
/* Session keys and network credentials live here, in driver memory only, from
 * the join until the radio is switched off. */
static struct q9_wpa session;
static struct q9_wifi_join network;
static enum { RECONNECT_IDLE, RECONNECT_SCAN, RECONNECT_JOIN } reconnecting;
static unsigned attempts;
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
#ifdef Q9_HOST_WPA
static int new_session(struct pi400_station *station)
{
    clock_host=&station->host;
    q9_clear_private(&session,sizeof session);
    station->boot.supplicant=&session;
    return rng200_read((void *)(uintptr_t)0xfe104000,q9_pi_millis,session.snonce,32)?-1:0;
}
#endif
/* Several access points may share one name. Join the strongest. */
static void choose(struct pi400_station *station,const struct q9_wifi_join *join)
{
    const struct brcm_ap *ap=brcm_scan_best(&station->scan,join->ssid,join->ssid_len);
    for(unsigned i=0;i<sizeof station->boot.target;i++)
        station->boot.target[i]=ap?ap->bssid[i]:0;
}
static int join_trial(struct pi400_station *station,uint8_t *profile,int enroll)
{
    struct q9_wifi_join join={0};
    int n;
#ifdef Q9_HOST_WPA
    if(new_session(station)) { say("Wi-Fi: RNG unavailable\r\n");return -1; }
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
        /* One passive scan can miss a beacon. The join itself decides. */
        if(!q9_profile_unpack(&join,profile,Q9_PROFILE_SIZE)) goto cancel;
#ifdef Q9_HOST_WPA
        network=join;
#endif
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
    choose(station,&join);
#ifdef Q9_HOST_WPA
    uint8_t ssid[sizeof join.ssid];
    unsigned ssid_len=join.ssid_len;
    memcpy(ssid,join.ssid,sizeof ssid);
#endif
    if(profile && !enroll) {
        int rc=brcm_join_begin(&station->boot,&join);
        return rc==BRCM_PENDING ? -Q9_ERR_EAGAIN : rc;
    }
    if(brcm_join_profile(&station->boot,&join,enroll?profile:NULL)) {
        say("Wi-Fi: failed at ");say(station->boot.stage);say("\r\n");
        return -1;
    }
    say("Wi-Fi: WPA2 authenticated\r\n");
#ifdef Q9_HOST_WPA
    /* The driver reads this passphrase once. Reconnect with the derived key. */
    if(station->boot.supplicant) {
        network=(struct q9_wifi_join){.ssid_len=ssid_len,.key_len=sizeof session.pmk,.binary_pmk=1};
        memcpy(network.ssid,ssid,sizeof ssid);
        memcpy(network.key,session.pmk,sizeof session.pmk);
    }
#endif
    return 0;
cancel:
    q9_clear_private(&join,sizeof join);
    say("Wi-Fi: cancelled\r\n");
    return -1;
}
/* A privileged scan arms one enrollment or profile join.
 * Keep only the resident keyboard service, never a staging buffer pointer. */
static int armed;
static struct brcm_scan survey;
static enum { SURVEY_NONE, SURVEY_RUNNING, SURVEY_DONE } surveying;
static unsigned survey_next;
static void finish_trial(struct pi400_station *station,const struct q9a_driver_services *services,int stop)
{
    if(stop) {
        station->boot.survey=0;
        surveying=SURVEY_NONE;
        q9_clear_private(&survey,sizeof survey);
#ifdef Q9_HOST_WPA
        q9_clear_private(&session,sizeof session);
        q9_clear_private(&network,sizeof network);
        reconnecting=RECONNECT_IDLE;
        station->boot.supplicant=NULL;
        clock_host=0;
#endif
        station->boot.joining=station->boot.keyed=station->boot.link=0;
        if(station->ready) (void)q9_pi400_radio_off(services);
        station->ready=0;
    }
    q9_clear_private(&station->scan,sizeof station->scan);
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
        rc=join_trial(station,profile,enroll);
        if(rc==-Q9_ERR_EAGAIN) return rc;
    }
#else
    (void)profile;(void)enroll;
    int rc=-1;
#endif
    int retry=0;
#ifdef Q9_HOST_WPA
    /* A saved network stays the goal while the radio works. */
    retry=rc && !enroll && network.binary_pmk;
    if(retry) station->boot.link=station->boot.keyed=0;
    reconnecting=RECONNECT_IDLE;
#endif
    finish_trial(station,services,rc && !retry);
    return rc;
}
static int survey_active(struct pi400_station *station)
{
    return surveying==SURVEY_RUNNING && !survey.complete &&
           (uint32_t)(station->host.io.millis(station->host.io.context)-survey.started)<BRCM_SURVEY_LIMIT;
}
static int survey_expired(struct pi400_station *station)
{
    enum { GRACE=1000 };
    return (uint32_t)(station->host.io.millis(station->host.io.context)-survey.started)>BRCM_SURVEY_LIMIT+GRACE;
}
static int radio_joining(const struct pi400_station *station)
{
#ifdef Q9_HOST_WPA
    if(reconnecting!=RECONNECT_IDLE) return 1;
#endif
    return station->boot.joining!=0;
}
int pi400_survey(struct pi400_station *station)
{
    if(station->uploading || station->scanning) return -Q9_ERR_EVBUSY;
    if(!station->ready) return -Q9_ERR_NOTRDY;
    /* An abandoned search does not answer a much later question, and the
     * events of an unfinished one belong to whoever joins now. */
    if(surveying==SURVEY_RUNNING && (survey_expired(station) || (!survey.complete && radio_joining(station)))) {
        station->boot.survey=0;
        surveying=SURVEY_NONE;
    }
    if(surveying!=SURVEY_RUNNING) {
        if(radio_joining(station)) return -Q9_ERR_EVBUSY;
        surveying=SURVEY_NONE;
        int rc=brcm_survey_begin(&station->boot,&survey);
        if(rc) return rc==Q9_SD_RESPONSE?-Q9_ERR_EVBUSY:-Q9_WIFI_SCAN_FAILED; /* refused for now, or a dead bus */
        surveying=SURVEY_RUNNING;
        return -Q9_ERR_EAGAIN;
    }
    int rc=brcm_survey_poll(&station->boot,&survey);
    if(rc==BRCM_SCAN_PENDING) return -Q9_ERR_EAGAIN;
    surveying=SURVEY_NONE;
    if(rc==Q9_SD_RESPONSE) return -Q9_ERR_EVBUSY;
    /* Whatever a search that ran out of time has found is still true. */
    if(rc && (rc!=Q9_SD_TIMEOUT || !survey.count)) return -Q9_WIFI_SCAN_FAILED;
    for(unsigned i=1;i<survey.count;i++) for(unsigned j=i;j && survey.ap[j].rssi>survey.ap[j-1].rssi;j--) {
        struct brcm_ap ap=survey.ap[j];
        survey.ap[j]=survey.ap[j-1];survey.ap[j-1]=ap;
    }
    surveying=SURVEY_DONE;
    survey_next=0;
    return 0;
}
int pi400_survey_page(struct pi400_station *station,struct q9_wifi_scan *page)
{
    if(surveying!=SURVEY_DONE) return -Q9_ERR_NOTRDY;
    memset(page,0,sizeof *page);
    page->total=survey.count;
    page->overflow=survey.overflow;
    while(page->count<Q9_WIFI_PAGE && survey_next<survey.count) {
        const struct brcm_ap *ap=&survey.ap[survey_next++];
        struct q9_wifi_network *n=&page->network[page->count++];
        memcpy(n->bssid,ap->bssid,sizeof n->bssid);
        memcpy(n->ssid,ap->ssid,sizeof n->ssid);
        n->length=ap->length;n->channel=ap->channel;n->flags=ap->security;
        n->rssi=ap->rssi<INT8_MIN?INT8_MIN:ap->rssi>0?0:ap->rssi;
#ifdef Q9_HOST_WPA
        const struct brcm_boot *b=&station->boot;
        if(b->link && b->keyed && b->supplicant && !memcmp(b->supplicant->ap,ap->bssid,sizeof ap->bssid))
            n->flags|=Q9_WIFI_CURRENT;
#else
        (void)station;
#endif
    }
    return 0;
}
int pi400_reconnect(struct pi400_station *station,const struct q9a_driver_services *services,int force)
{
    (void)services;
#ifdef Q9_HOST_WPA
    struct brcm_boot *b=&station->boot;
    if(!station->ready || station->uploading || station->scanning || armed || !network.binary_pmk) return -1;
    int rc;
    switch(reconnecting) {
    case RECONNECT_IDLE:
        if(b->joining) return -1; /* the join command owns this attempt */
        if(b->link && b->keyed && !force) return 0;
        /* Let a survey finish. It ends by itself even if its caller is gone. */
        if(survey_active(station)) {
            if(!(b->link && b->keyed)) (void)brcm_survey_poll(b,&survey);
            return -Q9_ERR_EVBUSY;
        }
        rc=brcm_leave(b);
        if(!rc) rc=brcm_scan_begin(b,&station->scan);
        if(rc) return rc;
        reconnecting=RECONNECT_SCAN;
        return -Q9_ERR_EAGAIN;
    case RECONNECT_SCAN: {
        rc=brcm_scan_poll(b,&station->scan);
        if(rc==BRCM_SCAN_PENDING) return -Q9_ERR_EAGAIN;
        reconnecting=RECONNECT_IDLE;
        if(rc && rc!=Q9_SD_TIMEOUT) return rc;
        struct q9_wifi_join join=network;
        /* Let the firmware pick every other time, should a choice not work. */
        if(attempts++&1) q9_clear_private(b->target,sizeof b->target);
        else choose(station,&join);
        rc=new_session(station);
        if(!rc) rc=brcm_join_begin(b,&join);
        q9_clear_private(&join,sizeof join);
        if(rc!=BRCM_PENDING) return rc?rc:-1;
        reconnecting=RECONNECT_JOIN;
        return -Q9_ERR_EAGAIN;
    }
    case RECONNECT_JOIN:
        rc=b->joining?brcm_join_poll(b):-1;
        if(rc==BRCM_PENDING) return -Q9_ERR_EAGAIN;
        reconnecting=RECONNECT_IDLE;
        if(!rc) attempts=0;
        return rc;
    }
#else
    (void)station;(void)force;
#endif
    return -1;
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
    if(!rc && t->join) rc=join_trial(station,NULL,0);
    finish_trial(station,services,rc || !t->join);
    return rc;
}

#include "q9wifi_files.h"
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
    if(!off) {
        /* A new upload ends the background search for the previous network. */
        if(station->ready) finish_trial(station,services,1);
        staged=0;armed=0;
    }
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
