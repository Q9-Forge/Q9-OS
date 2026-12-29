#include "../scan.h"
#include <assert.h>
#include <string.h>
int main(void)
{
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
