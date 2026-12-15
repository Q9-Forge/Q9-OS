/* The GPIO property returns status in the GPIO-number word, unlike power
 * and clock properties, which echo their device/clock ID.
 * See raspberrypi/linux drivers/gpio/gpio-raspberrypi-exp.c. */
#ifndef Q9_SD_FIRMWARE_H
#define Q9_SD_FIRMWARE_H
#include <stdint.h>
enum { Q9_SD_RATE=0x30002, Q9_SD_MEASURED=0x30047, Q9_SD_EMMC=1, Q9_SD_EMMC2=12 };
struct q9_sd_reply { uint32_t transport,code,length,status,value; };
static inline int q9_sd_property(int (*mailbox)(volatile uint32_t *),
    uint32_t tag,uint32_t id,uint32_t value,uint32_t *result,struct q9_sd_reply *reply)
{
    /* Clock queries send just the ID. The reply needs space for ID and Hz. */
    uint32_t length=(tag==Q9_SD_RATE || tag==Q9_SD_MEASURED)?4:8;
    volatile uint32_t msg[8] __attribute__((aligned(16)))={32,0,tag,8,length,id,value,0};
    int ok=mailbox(msg);
    if(reply) *reply=(struct q9_sd_reply){(uint32_t)ok,msg[1],msg[4],msg[5],msg[6]};
    if(!ok || msg[1]!=0x80000000) return -1;
    if(tag==0x38041) {
        /* SET_GPIO_STATE can leave the tag response flag/length unchanged.
         * Linux checks the completed message and GPIO status word instead;
         * Barebox documents this exception in its 2020-01-07 mailbox fix.
         * An ignored tag still contains the requested GPIO and is rejected. */
        if(msg[5]) return -1;
        *result=value;return 0;
    }
    if(msg[4]!=0x80000008 || msg[5]!=id) return -1;
    *result=msg[6];return 0;
}
/* Never guess a divisor if neither firmware query identifies a usable clock. */
static inline int q9_sd_clock(int (*mailbox)(volatile uint32_t *),uint32_t id,uint32_t *hz,
                              struct q9_sd_reply *reply)
{
    uint32_t rate;
    for(unsigned i=0;i<2;i++) {
        uint32_t tag=i?Q9_SD_MEASURED:Q9_SD_RATE;
        if(!q9_sd_property(mailbox,tag,id,0,&rate,reply) &&
           rate>=400000 && rate<=1000000000) {
            *hz=rate;
            return 0;
        }
    }
    return -1;
}
#endif
