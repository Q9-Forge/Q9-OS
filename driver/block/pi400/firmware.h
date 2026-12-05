/* The GPIO property returns status in the GPIO-number word, unlike power
 * and clock properties, which echo their device/clock ID.
 * See raspberrypi/linux drivers/gpio/gpio-raspberrypi-exp.c. */
#ifndef Q9_SD_FIRMWARE_H
#define Q9_SD_FIRMWARE_H
#include <stdint.h>
struct q9_sd_reply { uint32_t transport,code,length,status,value; };
static inline int q9_sd_property(int (*mailbox)(volatile uint32_t *),
    uint32_t tag,uint32_t id,uint32_t value,uint32_t *result,struct q9_sd_reply *reply)
{
    volatile uint32_t msg[8] __attribute__((aligned(16)))={32,0,tag,8,8,id,value,0};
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
#endif
