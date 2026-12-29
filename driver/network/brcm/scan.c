#include "scan.h"
#include "chip.h"

static unsigned le16(const uint8_t *p) { return p[0]|(unsigned)p[1]<<8; }
static uint32_t little(const uint8_t *p) { return le16(p)|(uint32_t)le16(p+2)<<16; }
static uint32_t network(const uint8_t *p)
{
    return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];
}

static void remember(struct brcm_scan *s,const uint8_t *p)
{
    unsigned slot=0;
    for(;slot<s->count;slot++) {
        unsigned i=0;
        while(i<6 && s->ap[slot].bssid[i]==p[8+i]) i++;
        if(i==6) break;
    }
    int rssi=(int16_t)le16(p+78);
    if(slot==BRCM_SCAN_COUNT) {
        /* A crowded band must not hide a nearby access point. */
        s->overflow=1;
        slot=0;
        for(unsigned i=1;i<BRCM_SCAN_COUNT;i++) if(s->ap[i].rssi<s->ap[slot].rssi) slot=i;
        if(s->ap[slot].rssi>=rssi) return;
        s->ap[slot]=(struct brcm_ap){0};
    }
    if(slot==s->count) s->count++;
    struct brcm_ap *a=&s->ap[slot];
    for(unsigned i=0;i<6;i++) a->bssid[i]=p[8+i];
    if(p[18]) {
        a->length=p[18];
        for(unsigned i=0;i<a->length;i++) a->ssid[i]=p[19+i];
    }
    a->channel=p[72];
    a->rssi=rssi;
}

/* Input starts at the BDC header. Ethernet and event headers are in
 * network order. The escan payload and BSS records are little endian. */
int brcm_scan_event(struct brcm_scan *s,const uint8_t *p,unsigned n)
{
    if(n<4) return Q9_SD_RESPONSE;
    unsigned skip=4+4U*p[3];
    if(n<skip+72) return Q9_SD_RESPONSE;
    p+=skip;n-=skip;
    if(p[12]!=0x88 || p[13]!=0x6c || p[19]!=0 || p[20]!=0x10 ||
       p[21]!=0x18 || network(p+28)!=BRCM_ESCAN_EVENT) return 0;
    unsigned size=network(p+44);
    uint32_t status=network(p+32);
    if(size>n-72) return Q9_SD_RESPONSE;
    p+=72;
    if(size && size<12) return Q9_SD_RESPONSE;
    if(size && le16(p+8)!=s->sync) return 0;
    s->events++;
    s->status=status;
    if(status==0) { s->complete=1;return 0; }
    if(status!=8 || !size || little(p)>size || little(p)<12) return Q9_SD_RESPONSE;
    unsigned left=little(p)-12,count=le16(p+10);
    p+=12;
    for(unsigned i=0;i<count;i++) {
        if(left<80 || little(p)!=109) return Q9_SD_RESPONSE;
        unsigned len=little(p+4);
        if(len<80 || len>left || p[18]>32) return Q9_SD_RESPONSE;
        remember(s,p);
        left-=len;p+=len;
    }
    return 0;
}

const struct brcm_ap *brcm_scan_best(const struct brcm_scan *s,const uint8_t *name,unsigned n)
{
    const struct brcm_ap *best=0;
    if(!n || n>32) return 0;
    for(unsigned i=0;i<s->count;i++) {
        const struct brcm_ap *a=&s->ap[i];
        if(a->length!=n) continue;
        unsigned j=0;
        while(j<n && name[j]==a->ssid[j]) j++;
        if(j==n && (!best || a->rssi>best->rssi)) best=a;
    }
    return best;
}

int brcm_scan_contains(const struct brcm_scan *s,const uint8_t *name,unsigned n)
{
    return brcm_scan_best(s,name,n)!=0;
}
