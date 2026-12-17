#include "sdhci.h"
static uint32_t csd(struct q9_sd *s,unsigned word)
{
    /* SDHCI strips the bottom CRC byte. Restore the bit numbering. */
    return (rd(s,RESP+4*word)<<8) | (word ? rd(s,RESP+4*word-4)>>24 : 0);
}
#include "card.h"
int q9_sd_init(struct q9_sd *s,const struct q9_sd_io *io,uint32_t hz)
{
    if(sdhci_start(s,io,hz,1)) return s->error;
    return identify(s);
}
int q9_sd_read(struct q9_sd *s,uint64_t sector,void *buffer)
{
    if(!valid_sector(s,sector,buffer)) return Q9_SD_RANGE;
    wr(s,BLOCK,(1U<<16)|512);
    if(r1(s,17,(uint32_t)sector,R1|(1U<<21)|(1U<<4)) || interrupt(s,1U<<5)) return s->error;
    unsigned char *out=buffer;
    for(unsigned i=0;i<512;i+=4) {
        uint32_t v=rd(s,DATA);
        for(unsigned j=0;j<4;j++) out[i+j]=(unsigned char)(v>>(j*8));
    }
    if(interrupt(s,2)) return s->error;
    return 0;
}
#if !Q9_SD_READ_ONLY
int q9_sd_write(struct q9_sd *s,uint64_t sector,const void *buffer)
{
    if(!valid_sector(s,sector,buffer)) return Q9_SD_RANGE;
    wr(s,BLOCK,(1U<<16)|512);
    if(r1(s,24,(uint32_t)sector,R1|(1U<<21)) || interrupt(s,1U<<4)) return s->error;
    const unsigned char *in=buffer;
    for(unsigned i=0;i<512;i+=4) {
        uint32_t v=0;for(unsigned j=0;j<4;j++) v|=(uint32_t)in[i+j]<<(j*8);
        wr(s,DATA,v);
    }
    if(interrupt(s,2)) return s->error;
    return q9_sd_sync(s);
}
#endif
