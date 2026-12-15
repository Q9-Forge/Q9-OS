#include <assert.h>
#include <stdio.h>
#include "../bcm/firmware.h"
static unsigned fault,calls,clock_id=12;
static uint32_t configured=100000000, measured=96000000;
static uint32_t gpio_length=0x80000008;
static int mailbox(volatile uint32_t *m)
{
    assert(!((uintptr_t)m&15));
    assert(m[0]==32 && !m[1] && m[3]==8 && m[4]==((m[2]==0x30002 || m[2]==0x30047)?4:8) && !m[7]);
    ++calls;
    if(fault==1) return 0;
    m[1]=0x80000000;m[4]=fault==2?8:0x80000008;
    if(m[2]==0x38041) {
        assert(m[5]==132 && !m[6]);
        if(fault!=2) m[4]=gpio_length;
        m[5]=fault==3?132:0; /* zero status replaces the requested GPIO */
    } else if(m[2]==0x28001) {
        assert(m[5]==0 && m[6]==3);m[6]=1;
    } else {
        assert((m[2]==0x30002 || m[2]==0x30047) && m[5]==clock_id && !m[6]);
        m[6]=m[2]==0x30002?configured:measured;
        if(fault==4 && m[2]==0x30002) m[4]=4;
        if(fault==3) m[5]=0; /* clocks must still echo their ID */
    }
    return 1;
}
int main(void)
{
    uint32_t result=99;
    assert(!q9_sd_property(mailbox,0x38041,132,0,&result,0) && !result);
    assert(!q9_sd_property(mailbox,0x28001,0,3,&result,0) && result==1);
    assert(!q9_sd_property(mailbox,0x30002,12,0,&result,0) && result==100000000);
    gpio_length=8; /* unchanged tag header, successful GPIO status */
    assert(!q9_sd_property(mailbox,0x38041,132,0,&result,0));
    gpio_length=0x80000004; /* status-only response */
    assert(!q9_sd_property(mailbox,0x38041,132,0,&result,0));
    for(fault=1;fault<=3;fault++) {
        result=99;
        if(fault==2) assert(!q9_sd_property(mailbox,0x38041,132,0,&result,0));
        else assert(q9_sd_property(mailbox,0x38041,132,0,&result,0)==-1 && result==99);
        result=99;
        assert(q9_sd_property(mailbox,0x30002,12,0,&result,0)==-1 && result==99);
    }
    for(fault=1;fault<=3;fault++) {
        result=99;calls=0;
        assert(q9_sd_clock(mailbox,Q9_SD_EMMC2,&result,0)==-1 && result==99 && calls==2);
    }
    fault=0;calls=0;
    assert(!q9_sd_clock(mailbox,Q9_SD_EMMC2,&result,0) && result==configured && calls==1);
    clock_id=1;
    assert(!q9_sd_clock(mailbox,Q9_SD_EMMC,&result,0) && result==configured);
    clock_id=12;
    fault=4;calls=0;
    assert(!q9_sd_clock(mailbox,Q9_SD_EMMC2,&result,0) && result==measured && calls==2);
    fault=0;configured=0;calls=0;
    assert(!q9_sd_clock(mailbox,Q9_SD_EMMC2,&result,0) && result==measured && calls==2);
    measured=0;result=99;
    assert(q9_sd_clock(mailbox,Q9_SD_EMMC2,&result,0)==-1 && result==99);
    configured=399999;measured=1000000001;
    assert(q9_sd_clock(mailbox,Q9_SD_EMMC2,&result,0)==-1 && result==99);
    puts("SD mailbox GPIO status, clock/power identity and failure tests passed");
}
