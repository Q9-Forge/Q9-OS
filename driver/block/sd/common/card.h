/* Shared SDHC/SDXC protocol. Host supplies command, csd, clock_rate
 * and the response encodings. No function pointers into PIC module text. */
#pragma once
#define CARD_ERRORS 0xfdffe008U
static int r1(struct q9_sd *s,unsigned index,uint32_t arg,uint32_t flags)
{
    if(command(s,index,arg,flags)) return s->error;
    return s->last_response&CARD_ERRORS?fail(s,Q9_SD_RESPONSE):0;
}
static int identify(struct q9_sd *s)
{
    if(command(s,0,0,0) || command(s,8,0x1aa,R1)) return s->error;
    if((s->last_response&0xfff)!=0x1aa) return fail(s,Q9_SD_UNSUPPORTED);
    uint32_t start=now(s);
    for(;;) {
        if(r1(s,55,0,R1)) return s->error;
        if(!(s->last_response&32)) return fail(s,Q9_SD_RESPONSE);
        /* Request high capacity, 3.2-3.4V; never request 1.8V switching. */
        if(command(s,41,0x40300000,R3)) return s->error;
        s->ocr=s->last_response;
        if(s->ocr&0x80000000) break;
        if((uint32_t)(now(s)-start)>=2000) return fail(s,Q9_SD_TIMEOUT);
        delay(s,10);
    }
    if(!(s->ocr&0x40000000)) return fail(s,Q9_SD_UNSUPPORTED);
    if(command(s,2,0,R2) || command(s,3,0,R1)) return s->error;
    if((s->last_response&0xe000) || !(s->last_response&0xffff0000)) return fail(s,Q9_SD_RESPONSE);
    s->rca=s->last_response&0xffff0000;
    if(command(s,9,s->rca,R2)) return s->error;
    if((csd(s,3)>>30)!=1) return fail(s,Q9_SD_UNSUPPORTED);
    uint32_t size=((csd(s,2)&63)<<16)|(csd(s,1)>>16);
    s->sectors=((uint64_t)size+1)*1024;
    if(r1(s,7,s->rca,R1B) || clock_rate(s,25000000)) return s->error;
    s->ready=1;return 0;
}
static int valid_sector(struct q9_sd *s,uint64_t sector,const void *buffer)
{
    return s->ready && buffer && sector<s->sectors && sector<=UINT32_MAX;
}
int q9_sd_sync(struct q9_sd *s)
{
    if(!s->ready) return Q9_SD_RANGE;
    uint32_t start=now(s);
    do {
        if(r1(s,13,s->rca,R1)) return s->error;
        if((s->last_response&0x1f00)==0x900) return 0; /* ready, TRAN state */
    } while((uint32_t)(now(s)-start)<1000);
    return fail(s,Q9_SD_TIMEOUT);
}
