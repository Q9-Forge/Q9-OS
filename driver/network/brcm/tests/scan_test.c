#include "../scan.h"
#include "q9wifi_scan.h"
#include <assert.h>
#include <string.h>
/* Channel and protection, from records with information elements. */
static void put(uint8_t *p,unsigned v) { p[0]=v;p[1]=v>>8; }
static const struct brcm_ap *hear(struct brcm_scan *s,unsigned chanspec,unsigned control,
                                  unsigned capability,const uint8_t *ie,unsigned size)
{
    static uint8_t data[8+72+12+128+64];
    unsigned len=128+size;
    memset(data,0,sizeof data);
    *s=(struct brcm_scan){.sync=0x5139};
    data[3]=1;
    uint8_t *e=data+8,*r=e+72,*a=r+12;
    e[12]=0x88;e[13]=0x6c;e[20]=16;e[21]=24;e[31]=69;e[35]=8;e[47]=12+len;
    put(r,12+len);r[8]=0x39;r[9]=0x51;r[10]=1;
    a[0]=109;put(a+4,len);put(a+16,capability);put(a+72,chanspec);a[88]=control;
    put(a+116,128);put(a+120,size);
    memcpy(a+128,ie,size);
    assert(!brcm_scan_event(s,data,8+72+12+len) && s->count==1);
    /* Lengths from the air never lead outside the record. */
    struct brcm_scan other={.sync=0x5139};
    a[120]=255;assert(!brcm_scan_event(&other,data,8+72+12+len));
    a[120]=size;a[116]=250;assert(!brcm_scan_event(&other,data,8+72+12+len));
    return &s->ap[0];
}
static void details(void)
{
    struct brcm_scan s;
    static const uint8_t wpa2[]={0,1,'x',48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};
    static const uint8_t mixed[]={48,24,1,0,0,15,172,4,1,0,0,15,172,4,2,0,0,15,172,2,0,15,172,8,0,0};
    static const uint8_t login[]={48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,1,0,0};
    static const uint8_t old[]={221,6,0,0x50,0xf2,1,1,0};
    static const uint8_t cut[]={48,200,1,0,0,15};
    assert(hear(&s,0x100b,0,0x11,wpa2,sizeof wpa2)->security==(Q9_WIFI_PRIVATE|Q9_WIFI_WPA2));
    assert(s.ap[0].channel==11);
    assert(hear(&s,0x100b,0,0x11,mixed,sizeof mixed)->security==(Q9_WIFI_PRIVATE|Q9_WIFI_WPA2|Q9_WIFI_WPA3));
    assert(hear(&s,0x100b,0,0x11,login,sizeof login)->security==(Q9_WIFI_PRIVATE|Q9_WIFI_WPA2|Q9_WIFI_LOGIN));
    assert(hear(&s,0x100b,0,0x11,old,sizeof old)->security==(Q9_WIFI_PRIVATE|Q9_WIFI_WPA));
    assert(hear(&s,0x100b,0,0x11,cut,sizeof cut)->security==Q9_WIFI_PRIVATE);
    assert(!hear(&s,0x100b,0,1,cut,0)->security);
    assert(hear(&s,0xe02a,36,0,cut,0)->channel==36); /* the record names it */
    assert(hear(&s,0xe02a,0,0,cut,0)->channel==36);  /* 80 MHz, lowest quarter */
    assert(hear(&s,0xe32a,0,0,cut,0)->channel==48);
    assert(hear(&s,0xd826,0,0,cut,0)->channel==36);  /* 40 MHz */
    assert(hear(&s,0xd926,0,0,cut,0)->channel==40);
}
int main(void)
{
    details();
    struct brcm_scan s={.sync=0x5139};
    uint8_t data[208]={0};
    data[3]=1;
    uint8_t *e=data+8,*r=e+72,*a=r+12;
    e[12]=0x88;e[13]=0x6c;e[20]=16;e[21]=24;
    e[31]=69;e[35]=8;e[47]=128;
    r[0]=128;r[8]=0x39;r[9]=0x51;r[10]=1;
    a[0]=109;a[4]=116;a[8]=1;a[18]=4;
    memcpy(a+19,"test",4);a[72]=11;a[78]=210;a[79]=255;
    for(unsigned n=0;n<sizeof data;n++) assert(brcm_scan_event(&s,data,n)<0);
    assert(!s.count);
    assert(!brcm_scan_event(&s,data,sizeof data));
    assert(s.count==1 && s.ap[0].rssi==-46 && s.ap[0].channel==11);
    assert(brcm_scan_contains(&s,a+19,4));
    assert(!brcm_scan_contains(&s,a+19,3));
    assert(!brcm_scan_contains(&s,(const uint8_t *)"Test",4));
    assert(!brcm_scan_contains(&s,a+19,0));
    a[18]=0;
    assert(!brcm_scan_event(&s,data,sizeof data) && s.count==1 && s.ap[0].length==4);
    a[18]=33;
    assert(brcm_scan_event(&s,data,sizeof data)<0);
    a[18]=0;a[4]=117;
    assert(brcm_scan_event(&s,data,sizeof data)<0);
    a[4]=116;r[8]++;
    assert(!brcm_scan_event(&s,data,sizeof data) && s.count==1);
    r[8]--;
    for(unsigned i=2;i<42;i++) {
        a[8]=i;
        assert(!brcm_scan_event(&s,data,sizeof data));
    }
    assert(s.count==BRCM_SCAN_COUNT && s.overflow && !s.complete);
    /* A stronger access point replaces the weakest of a full table. */
    a[8]=99;a[78]=226;a[18]=4;
    assert(!brcm_scan_event(&s,data,sizeof data) && s.count==BRCM_SCAN_COUNT);
    const struct brcm_ap *best=brcm_scan_best(&s,a+19,4);
    assert(best && best->bssid[0]==99 && best->rssi==-30);
    e[35]=0;e[47]=0;
    assert(!brcm_scan_event(&s,data,80) && s.complete);
}
