#pragma once
#include <stdint.h>
/* BCM2711 RNG200. The board supplies its mapping and monotonic clock. */
static inline int rng200_read(volatile uint32_t *reg,uint32_t (*millis)(void),
                              uint8_t *out,unsigned bytes)
{
    if(!(reg[0]&0x1fff)) {
        reg[4]=0x40000;
        reg[9]=2U<<8;
        reg[0]=0x7fff;
    }
    uint32_t start=millis(),last=0;
    unsigned seen=0;
    while(bytes) {
        if((reg[6]&0x80000020) || millis()-start>=500) return -1;
        if(reg[3]<=16 || !(reg[9]&255)) continue;
        uint32_t word=reg[8];
        if(seen && last==word) return -1;
        last=word;seen=1;
        for(unsigned i=0;i<4 && bytes;i++,bytes--) *out++=word>>(8*i);
    }
    return 0;
}
