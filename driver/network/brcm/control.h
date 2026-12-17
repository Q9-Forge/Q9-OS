#pragma once
#include "firmware.h"

/* Single outstanding BCDC transaction. Both directions fit one SDPCM
 * frame. Control replies may have a different data offset than requests. */
#define SDPCM_HEADER 12
#define BCDC_HEADER 16
#define PAYLOAD (SDPCM_HEADER+BCDC_HEADER)
#define FRAME_MAX 2048
#define WLC_UP 2U
#define GET_BSSID 23U
#define GET_VAR 262U
#define SET_VAR 263U

static uint32_t le32(const uint8_t *p)
{
    return p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
static unsigned frame_length(const uint8_t *p)
{
    unsigned len=le32(p)&65535;
    if((le32(p)>>16)!=(len^65535) || len<SDPCM_HEADER || len>FRAME_MAX ||
       p[7]<SDPCM_HEADER || p[7]>len) return 0;
    return len;
}
static int control_reply(struct brcm_boot *b,uint8_t *p,unsigned size,
                         uint32_t cmd,uint8_t **reply,unsigned *length)
{
    unsigned n=frame_length(p);
    if(!n || size<n || (p[5]&15) || n-p[7]<BCDC_HEADER) return Q9_SD_RESPONSE;
    uint8_t *h=p+p[7];
    uint32_t flags=le32(h+8);
    b->detail=flags;
    if(le32(h)!=cmd || (flags>>16)!=(b->sequence&65535)) return Q9_SD_RESPONSE;
    if(flags&1) {
        b->detail=le32(h+12);
        return Q9_SD_RESPONSE;
    }
    *reply=h+BCDC_HEADER;
    *length=n-p[7]-BCDC_HEADER;
    return 0;
}
