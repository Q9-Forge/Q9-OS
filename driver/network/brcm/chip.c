#include "chip.h"

/* Broadcom FullMAC SDIO function 1 exposes the ChipCommon backplane.
 * Do not start function 2 (network traffic) before firmware is running. */
#define CHIPCLKCSR 0x1000e
#define CLOCK_MANUAL 0x20
#define REQUEST_ALP 0x08
#define ALP_READY 0x40
#define FORCE_ALP 0x01
#define WINDOW_LOW 0x1000a
#define CHIPCOMMON 0x18000000U
#define ACCESS_32 0x8000

static uint32_t millis(struct q9_sd *s)
{
    return s->io.millis(s->io.context);
}

int q9_brcm_chip(struct q9_sd *s,const struct q9_sdio_id *id,uint32_t *chip)
{
    int family45=id->device==BRCM_SDIO_4345 || id->device==BRCM_SDIO_43455;
    if(id->vendor!=BRCM_SDIO_VENDOR || (!family45 && id->device!=BRCM_SDIO_43430) ||
       id->functions<2) return Q9_SD_UNSUPPORTED;
    if(q9_sdio_enable(s,1) ||
       q9_sdio_write8(s,1,CHIPCLKCSR,CLOCK_MANUAL|REQUEST_ALP)) return s->error;
    uint32_t start=millis(s);
    for(;;) {
        uint8_t clock;
        if(q9_sdio_read8(s,1,CHIPCLKCSR,&clock)) return s->error;
        if((clock&0x3f)!=(CLOCK_MANUAL|REQUEST_ALP)) return Q9_SD_RESPONSE;
        if(clock&ALP_READY) break;
        if((uint32_t)(millis(s)-start)>=100) return Q9_SD_TIMEOUT;
    }
    if(q9_sdio_write8(s,1,CHIPCLKCSR,CLOCK_MANUAL|FORCE_ALP)) return s->error;
    start=millis(s);
    while((uint32_t)(millis(s)-start)<2) {} /* At least 65 us to settle. */
    for(unsigned i=0;i<3;i++)
        if(q9_sdio_write8(s,1,WINDOW_LOW+i,CHIPCOMMON>>(8+8*i))) return s->error;
    uint32_t value;
    if(q9_sdio_read32(s,1,ACCESS_32,&value)) return s->error;
    /* Some radios share the same pre-firmware CIS product code. */
    unsigned part=value&0xffff;
    if(part==0x4345 ? (!family45 && id->functions!=3) : (part!=43430 || family45)) return Q9_SD_RESPONSE;
    *chip=value;
    return 0;
}
