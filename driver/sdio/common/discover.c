#include "discover.h"
#include "../../block/sd/common/sdhci.h"

#define R5_ERRORS 0xcb00U
static int direct(struct q9_sd *s,unsigned fn,uint32_t address,uint32_t op)
{
    if(fn>7 || address>0x1ffff) return fail(s,Q9_SD_RANGE);
    if(command(s,52,op|(fn<<28)|(address<<9),R1)) return s->error;
    return (s->last_response&R5_ERRORS)?fail(s,Q9_SD_RESPONSE):0;
}

int q9_sdio_read8(struct q9_sd *s,unsigned fn,uint32_t address,uint8_t *value)
{
    if(direct(s,fn,address,0)) return s->error;
    *value=(uint8_t)s->last_response;
    return 0;
}

int q9_sdio_write8(struct q9_sd *s,unsigned fn,uint32_t address,uint8_t value)
{
    return direct(s,fn,address,0x80000000U|value);
}

int q9_sdio_default_speed(struct q9_sd *s)
{
    return clock_rate(s,12500000);
}

int q9_sdio_enable(struct q9_sd *s,unsigned fn)
{
    uint8_t enabled,ready;
    if(!fn || fn>7) return fail(s,Q9_SD_RANGE);
    unsigned bit=1U<<fn;
    if(q9_sdio_read8(s,0,2,&enabled) ||
       q9_sdio_write8(s,0,2,enabled|bit)) return s->error;
    uint32_t start=now(s);
    do {
        if(q9_sdio_read8(s,0,3,&ready)) return s->error;
        if(ready&bit) return 0;
        delay(s,1);
    } while((uint32_t)(now(s)-start)<1000);
    return fail(s,Q9_SD_TIMEOUT);
}

/* The SDHCI data port needs complete words. Buffers may be unaligned.
 * In CMD53 byte mode a count of zero encodes 512 bytes. */
static int transfer(struct q9_sd *s,unsigned fn,uint32_t address,
                    uint8_t *dst,const uint8_t *src,unsigned n,unsigned increment)
{
    if(fn>7 || !n || n>512 || ((address|n)&3) || address>0x20000-(increment?n:1) ||
       (!src && !dst)) return fail(s,Q9_SD_RANGE);
    wr(s,BLOCK,(1U<<16)|n);
    uint32_t arg=(fn<<28)|(increment<<26)|(address<<9)|(n&511);
    if(src) arg|=1U<<31;
    if(command(s,53,arg,R1|(1U<<21)|(src?0:1U<<4))) return s->error;
    if(s->last_response&R5_ERRORS) return fail(s,Q9_SD_RESPONSE);
    if(interrupt(s,src?1U<<4:1U<<5)) return s->error;
    for(unsigned i=0;i<n;i+=4) {
        if(src) {
            uint32_t v=0;
            for(unsigned j=0;j<4;j++) v|=(uint32_t)src[i+j]<<(8*j);
            wr(s,DATA,v);
        } else {
            uint32_t v=rd(s,DATA);
            for(unsigned j=0;j<4;j++) dst[i+j]=(uint8_t)(v>>(8*j));
        }
    }
    return interrupt(s,2);
}

int q9_sdio_read(struct q9_sd *s,unsigned fn,uint32_t address,uint8_t *dst,unsigned n)
{
    return transfer(s,fn,address,dst,0,n,1);
}

int q9_sdio_write(struct q9_sd *s,unsigned fn,uint32_t address,const uint8_t *src,unsigned n)
{
    return transfer(s,fn,address,0,src,n,1);
}

int q9_sdio_fifo_read(struct q9_sd *s,unsigned fn,uint32_t address,uint8_t *dst,unsigned n)
{
    return transfer(s,fn,address,dst,0,n,0);
}

int q9_sdio_fifo_write(struct q9_sd *s,unsigned fn,uint32_t address,const uint8_t *src,unsigned n)
{
    return transfer(s,fn,address,0,src,n,0);
}

int q9_sdio_read32(struct q9_sd *s,unsigned fn,uint32_t address,uint32_t *value)
{
    uint8_t b[4];
    if(q9_sdio_read(s,fn,address,b,4)) return s->error;
    *value=b[0]|(uint32_t)b[1]<<8|(uint32_t)b[2]<<16|(uint32_t)b[3]<<24;
    return 0;
}

int q9_sdio_discover(struct q9_sd *s,const struct q9_sd_io *io,uint32_t hz,
                     struct q9_sdio_id *id)
{
    *id=(struct q9_sdio_id){0};
    if(sdhci_start(s,io,hz,0) || command(s,0,0,0) || command(s,5,0,R3)) return s->error;
    uint32_t voltage=s->last_response&0x00300000;
    unsigned functions=(s->last_response>>28)&7;
    if(!voltage || !functions) return fail(s,Q9_SD_UNSUPPORTED);
    uint32_t start=now(s);
    do {
        if(command(s,5,voltage,R3)) return s->error;
        if(s->last_response&0x80000000U) break;
        if((uint32_t)(now(s)-start)>=1000) return fail(s,Q9_SD_TIMEOUT);
        delay(s,10);
    } while(1);
    if(!(s->last_response&voltage) || ((s->last_response>>28)&7)!=functions)
        return fail(s,Q9_SD_RESPONSE);
    if(command(s,3,0,R1)) return s->error;
    s->rca=s->last_response&0xffff0000;
    if(!s->rca || (s->last_response&0xe000)) return fail(s,Q9_SD_RESPONSE);
    if(command(s,7,s->rca,R1B)) return s->error;
    if(s->last_response&0xfdffe008U) return fail(s,Q9_SD_RESPONSE);

    /* CCCR 09..0b points at the common Card Information Structure. */
    uint8_t rev,p[3];
    if(q9_sdio_read8(s,0,0,&rev)) return s->error;
    for(unsigned i=0;i<3;i++) if(q9_sdio_read8(s,0,9+i,p+i)) return s->error;
    uint32_t at=p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16;
    if(at<0x1000 || at>0x17fff) return fail(s,Q9_SD_RANGE);
    for(unsigned n=0;n<64 && at<=0x17fff;n++) {
        uint8_t type,len;
        if(q9_sdio_read8(s,0,at++,&type)) return s->error;
        if(type==0xff) break;
        if(!type) continue;
        if(at>0x17fff) return fail(s,Q9_SD_RANGE);
        if(q9_sdio_read8(s,0,at++,&len)) return s->error;
        if(len==0xff) break;
        if(at+len>0x18000) return fail(s,Q9_SD_RANGE);
        if(type==0x20) { /* CISTPL_MANFID */
            uint8_t b[4];
            if(len<4) return fail(s,Q9_SD_RESPONSE);
            for(unsigned i=0;i<4;i++) if(q9_sdio_read8(s,0,at+i,b+i)) return s->error;
            uint16_t vendor=b[0]|(uint16_t)b[1]<<8, device=b[2]|(uint16_t)b[3]<<8;
            if(!vendor || vendor==0xffff || device==0xffff) return fail(s,Q9_SD_RESPONSE);
            *id=(struct q9_sdio_id){vendor,device,functions,rev};
            return 0;
        }
        at+=len;
    }
    return fail(s,Q9_SD_UNSUPPORTED);
}
