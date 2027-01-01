/* The Pi 400 station against a simulated FullMAC radio and several access
 * points with one name: choice, handshake, lost M4, group keys, reconnect. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/hmac.h>
#include <wolfssl/wolfcrypt/aes.h>
#define rng200_read hardware_rng200_read
#include "../../../scf/bcmrng/rng200.h"
#undef rng200_read
static int rng200_read(volatile uint32_t *reg,uint32_t (*millis)(void),uint8_t *out,unsigned n)
{
    static uint8_t seed=1;
    (void)reg;(void)hardware_rng200_read;
    assert(millis());
    for(unsigned i=0;i<n;i++) out[i]=(uint8_t)(seed*7+i);
    seed++;
    return 0;
}
#include "../trial.c"

#define NAME "home"
#define SDIO_BASE 0x18003000U
enum { INFO_M1=0x008a, INFO_M2=0x010a, INFO_M3=0x13ca, INFO_M4=0x030a,
       INFO_GROUP=0x1382, INFO_GROUP_REPLY=0x0302 };
static struct ap { uint8_t id;const char *name;int rssi,up,refuse_direct; } air[]={
    {1,NAME,-70,1,0},{2,NAME,-45,1,0},{3,NAME,-60,1,0},{4,"other",-20,1,0}
};
static struct ap *joined;
static uint8_t gtk[16],gtk_index,counter,mask[16];
static unsigned lose_m4,m4_count,group_replies,pairwise_installs,group_installs,direct;
static unsigned roam_off,awake,radio_off_calls,scans;
static uint8_t installed[16],installed_index;
static uint32_t ticks;
static struct { uint8_t data[1024];unsigned size; } queue[64];
static unsigned head,tail,offset;
static uint8_t sync[2];
static const uint8_t station_mac[6]={2,0,0,0,0,9};

static uint32_t ms(void *ctx) { (void)ctx;return ++ticks; }
static void put(uint8_t *p,unsigned v) { p[0]=v>>8;p[1]=v; }
static unsigned get(const uint8_t *p) { return p[0]*256U+p[1]; }
static uint8_t *frame(unsigned channel,unsigned payload)
{
    assert(tail-head<64);
    uint8_t *p=queue[tail%64].data;
    unsigned n=12+payload;
    memset(p,0,sizeof queue[0].data);
    p[0]=n;p[1]=n>>8;p[2]=~n;p[3]=(~n)>>8;p[5]=channel;p[7]=12;
    queue[tail++%64].size=n;
    return p+12;
}
static void event(unsigned type,unsigned status,unsigned flags)
{
    if(!(mask[type/8]&(1U<<(type%8)))) return;
    uint8_t *p=frame(1,4+72);
    p[0]=0x20;p+=4;
    p[12]=0x88;p[13]=0x6c;p[20]=16;p[21]=24;
    p[27]=flags;p[31]=type;p[35]=status;
}
static void ethernet(const uint8_t *data,unsigned n)
{
    uint8_t *p=frame(2,4+n);
    p[0]=0x20;memcpy(p+4,data,n);
}
static void sign(uint8_t *p,unsigned n,uint8_t *out)
{
    Hmac h;uint8_t digest[20];
    assert(!wc_HmacInit(&h,NULL,INVALID_DEVID) && !wc_HmacSetKey(&h,WC_SHA,session.ptk,16));
    assert(!wc_HmacUpdate(&h,p,n) && !wc_HmacFinal(&h,digest));
    memcpy(out,digest,16);
}
static void key_message(unsigned info)
{
    static const uint8_t wrap_iv[8]={0xa6,0xa6,0xa6,0xa6,0xa6,0xa6,0xa6,0xa6};
    uint8_t f[14+99+96]={0},*p=f+14;
    memcpy(f,station_mac,6);f[11]=joined->id;f[6]=2;put(f+12,0x888e);
    p[0]=2;p[1]=3;p[4]=2;put(p+5,info);
    if(info!=INFO_GROUP) put(p+7,16);
    p[16]=++counter;
    if(info!=INFO_GROUP) for(unsigned i=0;i<32;i++) p[17+i]=joined->id*16+i;
    unsigned extra=0;
    if(info!=INFO_M1) {
        uint8_t plain[56]={0};
        unsigned n=0;
        if(info==INFO_M3) { memcpy(plain,q9_wpa_rsn,22);n=22; }
        memcpy(plain+n,(uint8_t[]){221,22,0,15,172,1,gtk_index,0},8);
        memcpy(plain+n+8,gtk,16);n+=24;
        if(n%8) { plain[n]=221;n=(n+7)&~7U; }
        int size=wc_AesKeyWrap(session.ptk+16,16,plain,n,p+99,96,wrap_iv);
        assert(size==(int)n+8);
        extra=size;
        put(p+97,extra);
    }
    put(p+2,95+extra);
    if(info!=INFO_M1) { uint8_t m[16];sign(p,99+extra,m);memcpy(p+81,m,16); }
    ethernet(f,14+99+extra);
}
static void new_group_key(unsigned index)
{
    for(unsigned i=0;i<16;i++) gtk[i]=(uint8_t)(index*40+counter+i);
    gtk_index=index;
}
static void from_station(const uint8_t *f,unsigned n)
{
    if(get(f+12)!=0x888e) { ethernet(f,n);return; } /* echo data */
    if(!joined) return;
    uint8_t copy[256];
    assert(n>=14+99 && n<=sizeof copy && f[5]==joined->id);
    memcpy(copy,f,n);
    uint8_t *p=copy+14,sent[16],want[16];
    unsigned info=get(p+5);
    memcpy(sent,p+81,16);memset(p+81,0,16);
    sign(p,4+get(p+2),want);
    assert(!memcmp(sent,want,16) && p[16]==counter);
    if(info==INFO_M2) key_message(INFO_M3);
    else if(info==INFO_M4) {
        m4_count++;
        if(lose_m4) { lose_m4--;key_message(INFO_M3); }
    } else { assert(info==INFO_GROUP_REPLY);group_replies++; }
}
static void join(const uint8_t *p,unsigned n)
{
    struct ap *best=NULL;
    int chosen=n==52;
    assert((n==36 || chosen) && p[0]==strlen(NAME) && !memcmp(p+4,NAME,4));
    direct+=chosen;
    for(unsigned i=0;i<sizeof air/sizeof *air;i++) {
        struct ap *a=&air[i];
        if(!a->up || strcmp(a->name,NAME)) continue;
        if(chosen && (a->refuse_direct || p[41]!=a->id)) continue;
        if(!best || a->rssi>best->rssi) best=a;
    }
    joined=best;
    if(!best) { event(0,3,0);return; }
    event(16,0,1);event(0,0,0);
    key_message(INFO_M1);
}
static void drop(void) { joined=NULL;event(6,0,0);event(16,0,0); }
static unsigned mute;
static void announce(void)
{
    scans++;
    if(mute) { mute--;return; }
    for(unsigned i=0;i<sizeof air/sizeof *air;i++) if(air[i].up) {
        uint8_t *p=frame(1,4+72+128);
        p[0]=0x20;p+=4;
        p[12]=0x88;p[13]=0x6c;p[20]=16;p[21]=24;p[31]=69;p[35]=8;p[47]=128;
        uint8_t *r=p+72,*a=r+12;
        r[0]=128;r[8]=sync[0];r[9]=sync[1];r[10]=1;
        a[0]=109;a[4]=116;a[8]=2;a[13]=air[i].id;
        a[18]=strlen(air[i].name);memcpy(a+19,air[i].name,a[18]);
        a[78]=air[i].rssi;a[79]=255;
    }
    uint8_t *p=frame(1,4+72);
    p[0]=0x20;p+=4;
    p[12]=0x88;p[13]=0x6c;p[20]=16;p[21]=24;p[31]=69;
}
static void control(const uint8_t *p,unsigned n)
{
    unsigned cmd=p[12]+256U*p[13],error=0;
    const uint8_t *in=p+28;
    n-=28;
    uint8_t reply[32]={0};
    int name_is=0;
#define IS(text) (name_is=!memcmp(in,text,sizeof text))
    if(cmd==262) {
        if(IS("event_msgs")) memcpy(reply,mask,16);
        else if(IS("cur_etheraddr")) memcpy(reply,station_mac,6);
        else { assert(IS("sup_wpa"));error=23; }
    } else if(cmd==263) {
        if(IS("event_msgs")) memcpy(mask,in+11,16);
        else if(IS("roam_off")) { assert(in[9]==1);roam_off++; }
        else if(IS("bcn_timeout")) error=23; /* firmware without this setting */
        else if(IS("wsec_key")) {
            const uint8_t *k=in+9;
            assert(k[4]==16 && k[112]==4);
            if(k[116]&2) { group_installs++;memcpy(installed,k+8,16);installed_index=k[0]; }
            else { pairwise_installs++;assert(!memcmp(k+8,session.ptk+32,16) && k[161]==joined->id); }
        } else assert(IS("wpaie") || IS("escan"));
    } else if(cmd==23) { reply[0]=2;reply[5]=joined?joined->id:0; }
    else if(cmd==86) { assert(!in[0]);awake++; }
    else if(cmd==52) { assert(n==12);if(joined) drop();else error=4; }
    uint8_t *r=frame(0,16+sizeof reply);
    memcpy(r,p+12,16);
    if(error) { r[8]|=1;r[12]=(uint8_t)-(int)error;r[13]=r[14]=r[15]=255; }
    memcpy(r+16,reply,sizeof reply);
    if(cmd==26) join(in,n);
    if(cmd==263 && IS("escan")) { memcpy(sync,in+12,2);announce(); }
    (void)name_is;
}
int q9_sdio_default_speed(struct q9_sd *s) { (void)s;return 0; }
int q9_sdio_enable(struct q9_sd *s,unsigned fn) { (void)s;(void)fn;return 0; }
int q9_sdio_write8(struct q9_sd *s,unsigned fn,uint32_t a,uint8_t v) { (void)s;(void)fn;(void)a;(void)v;return 0; }
int q9_sdio_read8(struct q9_sd *s,unsigned fn,uint32_t a,uint8_t *v) { (void)s;(void)fn;(void)a;*v=0;return 0; }
int q9_sdio_read32(struct q9_sd *s,unsigned fn,uint32_t a,uint32_t *v)
{ (void)s;(void)fn;(void)a;*v=head!=tail?0x40:0;return 0; }
int q9_sdio_write(struct q9_sd *s,unsigned fn,uint32_t a,const uint8_t *p,unsigned n)
{ (void)s;(void)fn;(void)a;(void)p;(void)n;return 0; }
int q9_sdio_read(struct q9_sd *s,unsigned fn,uint32_t a,uint8_t *p,unsigned n)
{ (void)s;(void)fn;(void)a;memset(p,0,n);return 0; }
int q9_sdio_fifo_write(struct q9_sd *s,unsigned fn,uint32_t a,const uint8_t *p,unsigned n)
{
    (void)s;(void)fn;(void)a;
    unsigned size=p[0]+256U*p[1];
    assert(size<=n);
    if((p[5]&15)==2) from_station(p+18,size-18);
    else control(p,size);
    return 0;
}
int q9_sdio_fifo_read(struct q9_sd *s,unsigned fn,uint32_t a,uint8_t *p,unsigned n)
{
    (void)s;(void)fn;(void)a;
    memset(p,0,n);
    if(head==tail) return 0;
    memcpy(p,queue[head%64].data+offset,n);
    offset+=n;
    if(offset>=queue[head%64].size) { head++;offset=0; }
    return 0;
}
int q9_pi400_radio_off(const struct q9a_driver_services *s) { (void)s;radio_off_calls++;return 0; }
int q9_pi400_wifi_probe(const struct q9a_driver_services *s,struct pi400_station *st,
                        const struct q9_firmware_source *src,int cooperative)
{ (void)s;(void)st;(void)src;(void)cooperative;return -1; }

static struct pi400_station st;
static const struct q9a_driver_services services;
static int settle_link(int force)
{
    int rc=pi400_reconnect(&st,&services,force);
    for(unsigned i=0;rc==-Q9_ERR_EAGAIN;i++) {
        assert(i<100000);
        rc=pi400_reconnect(&st,&services,0);
    }
    return rc;
}
static void receive_all(void)
{
    uint8_t f[1536];
    for(unsigned i=0;i<200;i++) (void)brcm_receive(&st.boot,f,sizeof f);
}
static void check_traffic(void)
{
    uint8_t f[60]={1,2,3},back[1536];
    assert(st.boot.link && st.boot.keyed && !brcm_send(&st.boot,f,sizeof f));
    int n=0;
    for(unsigned i=0;!n && i<10;i++) n=brcm_receive(&st.boot,back,sizeof back);
    assert(n==sizeof f && !memcmp(f,back,sizeof f));
    assert(!memcmp(installed,gtk,16) && installed_index==gtk_index);
}
static struct q9_wifi_scan page;
static int search(int associated)
{
    int rc;
    for(unsigned i=0;(rc=pi400_survey(&st))==-Q9_ERR_EAGAIN;i++) {
        assert(i<100000);
        if(associated) { uint8_t f[1536];(void)brcm_receive(&st.boot,f,sizeof f); }
    }
    return rc;
}
static void surveys(void)
{
    /* Traffic, a new group key and the search share one association. */
    unsigned before=group_installs;
    assert(pi400_survey(&st)==-Q9_ERR_EAGAIN);
    new_group_key(3);
    key_message(INFO_GROUP);
    assert(!search(1) && !pi400_survey_page(&st,&page));
    assert(page.count==4 && page.total==4 && !page.overflow);
    static const int order[]={4,2,3,1};
    for(unsigned i=0;i<4;i++) {
        const struct q9_wifi_network *n=&page.network[i];
        assert(n->bssid[5]==order[i] && n->rssi==air[order[i]-1].rssi);
        assert(!(n->flags&Q9_WIFI_CURRENT)==(order[i]!=joined->id));
    }
    assert(!pi400_survey_page(&st,&page) && !page.count);
    receive_all();
    assert(group_installs==before+1);
    check_traffic();

    /* A search without an answer ends and leaves the association alone. */
    mute=1;
    assert(search(1)==-Q9_WIFI_SCAN_FAILED && !st.boot.survey);
    assert(pi400_survey_page(&st,&page)==-Q9_ERR_NOTRDY);
    check_traffic();

    /* Its caller is gone and the link is lost: the way back is only delayed. */
    mute=1;
    assert(pi400_survey(&st)==-Q9_ERR_EAGAIN);
    drop();receive_all();
    assert(!st.boot.link && pi400_reconnect(&st,&services,0)==-Q9_ERR_EVBUSY);
    unsigned i=0;
    while(pi400_reconnect(&st,&services,0)==-Q9_ERR_EVBUSY) assert(++i<100000);
    assert(pi400_survey(&st)==-Q9_ERR_EVBUSY);
    int rc=settle_link(0);
    if(rc) rc=settle_link(0);
    assert(!rc);
    check_traffic();

    /* An answer nobody fetched is not shown to a much later question. */
    assert(pi400_survey(&st)==-Q9_ERR_EAGAIN);
    receive_all();
    unsigned seen=scans;
    ticks+=60000;
    assert(!search(1) && scans==seen+1);
    puts("PASS lists the networks in range beside a working association");
}
static int join_saved(void)
{
    uint8_t profile[Q9_PROFILE_SIZE];
    assert(q9_profile_pack(profile,(const uint8_t *)NAME,4,(uint8_t[32]){5,6,7}));
    assert(!brcm_scan_begin(&st.boot,&st.scan));
    int rc;
    while((rc=brcm_scan_poll(&st.boot,&st.scan))==BRCM_SCAN_PENDING) {}
    assert(!rc);
    st.ready=armed=1;
    while((rc=pi400_profile(&st,&services,profile,0))==-Q9_ERR_EAGAIN) {}
    return rc;
}
int main(void)
{
    st.boot.host=&st.host;st.host.io.millis=ms;
    st.boot.cr4=1;st.boot.sdio=SDIO_BASE;
    new_group_key(1);

    assert(pi400_reconnect(&st,&services,0)==-1);
    assert(pi400_survey(&st)==-Q9_ERR_NOTRDY && pi400_survey_page(&st,&page)==-Q9_ERR_NOTRDY);
    assert(!join_saved() && joined==&air[1] && direct==1);
    assert(roam_off==1 && awake==1 && pairwise_installs==1 && group_installs==1);
    check_traffic();
    assert(!pi400_reconnect(&st,&services,0));
    puts("PASS joins the strongest of several access points and keeps the radio there");

    key_message(INFO_M3); /* the access point missed M4 */
    receive_all();
    assert(m4_count==2 && pairwise_installs==1 && group_installs==1);
    check_traffic();
    puts("PASS answers a repeated M3 without installing a key again");

    new_group_key(2);
    key_message(INFO_GROUP);
    receive_all();
    assert(group_replies==1 && group_installs==2 && pairwise_installs==1);
    check_traffic();
    counter--;key_message(INFO_GROUP); /* replayed counter */
    receive_all();
    assert(group_replies==1 && group_installs==2);
    key_message(INFO_GROUP); /* reply was lost: same key, next counter */
    receive_all();
    assert(group_replies==2 && group_installs==2);
    key_message(INFO_GROUP);
    queue[(tail-1)%64].data[12+4+14+99]^=1; /* forged */
    receive_all();
    assert(group_replies==2 && group_installs==2 && st.boot.keyed);
    puts("PASS group key renewal, repeat, replay and forgery");

    surveys();
    assert(joined==&air[1]);
    air[1].up=0;drop();
    receive_all();
    assert(!st.boot.link && !st.boot.keyed);
    assert(!settle_link(0) && joined==&air[2]);
    check_traffic();
    puts("PASS loses its access point and joins the next strongest");

    air[0].up=air[2].up=0;drop();
    receive_all();
    for(unsigned i=0;i<3;i++) assert(settle_link(0)<0 && settle_link(0)!=-Q9_ERR_EAGAIN);
    air[0].up=1;
    assert(!settle_link(0) && joined==&air[0]);
    check_traffic();
    puts("PASS keeps trying while no access point is there");

    air[1].up=1;air[1].refuse_direct=1;
    int rc=settle_link(1);
    if(rc) rc=settle_link(0);
    assert(!rc && joined==&air[1]);
    check_traffic();
    puts("PASS drops a dead link on request and falls back to the choice of the radio");

    lose_m4=1;
    assert(!settle_link(1) || !settle_link(0));
    receive_all();
    check_traffic();

    struct q9_wifi_chunk chunk={.offset=0,.length=1};
    st.boot.keyed=0;
    assert(!pi400_stage(&st,&services,&chunk) && radio_off_calls==1);
    assert(pi400_reconnect(&st,&services,0)==-1);
    static const uint8_t none[sizeof network];
    assert(!memcmp(&network,none,sizeof network) && !session.pmk[0] && !session.pmk[1]);
    puts("PASS a new upload ends the search and wipes the credentials");

    for(unsigned i=0;i<4;i++) air[i].up=0;
    st.boot=(struct brcm_boot){.host=&st.host,.cr4=1,.sdio=SDIO_BASE};
    head=tail;offset=0;staged=0;joined=NULL;
    assert(join_saved()<0 && st.ready && radio_off_calls==1);
    assert(!search(0) && !pi400_survey_page(&st,&page) && !page.count);
    air[2].up=1;
    rc=settle_link(0);
    if(rc) rc=settle_link(0);
    assert(!rc && joined==&air[2]);
    check_traffic();
    puts("PASS a failed first join continues in the background");
}
