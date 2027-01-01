#include "../firmware.h"
#include "../scan.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static uint8_t scratch[BRCM_43456_SCRATCH],ram[0xc8000];
static unsigned r4,ioctrl,vector,bank;
static unsigned window,ticks,corrupt,silent,started,ack;
static unsigned station,event;
static unsigned pending,fault,received,offset;
static uint8_t response[512];
static uint32_t reset[3];
static const char *dir;
static unsigned load(const char *path,void *p,unsigned n)
{
    if(!dir) return 0;
    char name[1024];
    assert(!strncmp(path,"SYS/WIFI/",9));
    assert(snprintf(name,sizeof name,"%s/%s",dir,path+9)<(int)sizeof name);
    FILE *f=fopen(name,"rb");
    assert(f);
    unsigned size=fread(p,1,n,f);
    assert(feof(f));
    fclose(f);
    return size;
}
static uint32_t ms(void *ctx) { (void)ctx;return ticks++; }
int q9_sdio_default_speed(struct q9_sd *s) { (void)s;return 0; }
int q9_sdio_enable(struct q9_sd *s,unsigned fn)
{
    (void)s;assert(fn==2 && started);return 0;
}
int q9_sdio_write8(struct q9_sd *s,unsigned fn,uint32_t a,uint8_t v)
{
    (void)s;
    if(fn==0) {
        assert((a==0x110 && v==64) || (a==0x111 && v==0) ||
               (a==0x210 && v==0) || (a==0x211 && v==2));
        return 0;
    }
    assert(fn==1);
    if(a==0x10008) { assert(v==8);return 0; }
    if(a==0x1000e) { assert(started);return 0; }
    assert(a>=0x1000a && a<=0x1000c);
    unsigned shift=(a-0x1000a+1)*8;
    window=(window&~(255U<<shift))|((unsigned)v<<shift);
    return 0;
}
int q9_sdio_read8(struct q9_sd *s,unsigned fn,uint32_t a,uint8_t *v)
{
    (void)s;assert(fn==1 && a==0x1000e);*v=0xc0;return 0;
}
static unsigned addr(unsigned fn,uint32_t a,unsigned n)
{
    assert(fn==1 && a>=0x8000 && a+n<=0x10000 && n<=64 && !(n&3));
    return window+(a&0x7fff);
}
int q9_sdio_read32(struct q9_sd *s,unsigned fn,uint32_t a,uint32_t *v)
{
    (void)s;
    static const unsigned rom[]={
        0x4bf82a01,1,0x181000c5,0x4bf80e01,1,0x18004005,0x18101085,
        0x4bf81201,1,0x181020c5,0x4bf82901,1,0x18002005,15
    };
    static const unsigned r4rom[]={
        0x4bf83e01,1,0x18003005,0x18005005,0x181000c5,0x181050c5,
        0x4bf81201,1,0x181020c5,0x4bf82901,1,0x18002005,15
    };
    unsigned x=addr(fn,a,4);
    if(x==0x180000fc) *v=0x18109000;
    else if(r4 && x>=0x18109000 && x<0x18109000+sizeof r4rom) *v=r4rom[(x-0x18109000)/4];
    else if(r4 && x==0x18100408) *v=ioctrl;
    else if(r4 && x==0x18003004) *v=0x11;
    else if(r4 && x==0x18003044) *v=bank?0x21f:95;
    else if(x>=0x18109000 && x<0x18109000+sizeof rom) *v=rom[(x-0x18109000)/4];
    else if(x==0x18004000) *v=8<<4;
    else if(x==0x18004040) *v=7;
    else if(x==0x18002020) *v=silent?0:pending?0x40:0x80;
    else if(x==0x1800204c) *v=0x40008;
    else { assert(x>=0x18100800 && x<=0x18102800);*v=reset[(x>>12)&3]; }
    return 0;
}
int q9_sdio_write(struct q9_sd *s,unsigned fn,uint32_t a,const uint8_t *p,unsigned n)
{
    (void)s;
    unsigned x=addr(fn,a,n);
    if(r4 && x>=0x198000 && x<0x198000+sizeof ram) {
        assert(ioctrl==0x21 && !reset[0] && x-0x198000+n<=sizeof ram);
        memcpy(ram+(x-0x198000),p,n);
    } else if(r4 && !x) {
        assert(n==4 && !memcmp(p,scratch,4));
        vector=1;
    } else if(r4 && x==0x18100408) ioctrl=p[0];
    else if(r4 && x==0x18003040) bank=p[0];
    else if(x<sizeof ram) {
        assert(reset[0] && x+n<=sizeof ram);
        memcpy(ram+x,p,n);
    } else {
        assert(n==4);
        if(x>=0x18100800 && x<=0x18102800 && (x&4095)==0x800) {
            reset[(x>>12)&3]=p[0];
            if(x==0x18100800 && !p[0] && !(ioctrl&32)) started++;
        }
        if(x==0x18002040 && p[0]==2) ack++;
    }
    return 0;
}
int q9_sdio_read(struct q9_sd *s,unsigned fn,uint32_t a,uint8_t *p,unsigned n)
{
    (void)s;
    unsigned x=addr(fn,a,n);
    if(r4) x-=0x198000;
    assert(x+n<=sizeof ram);
    memcpy(p,ram+x,n);
    if(corrupt && x==32768) p[0]^=1;
    return 0;
}
int q9_sdio_fifo_write(struct q9_sd *s,unsigned fn,uint32_t a,const uint8_t *p,unsigned n)
{
    (void)s;
    if(station && p[5]==2) {
        assert(n==80 && p[7]==14 && p[14]==0x20);
        memcpy(response,p,n);
        pending=1;offset=0;
        return 0;
    }
    assert(fn==2 && a==0x8000 && n<=512 && n>=28 && !p[5] && p[7]==12);
    unsigned total=p[0]+256*p[1];
    assert(((total+3)&~3U)==n && p[2]+p[0]==255 && p[3]+p[1]==255);
    assert(p[22]==p[4]+1 && !p[23]);
    memset(response,0,sizeof response);
    memcpy(response,p,28);
    if(fault==7 && station==2) {
        assert(p[12]==6 && p[13]==1 && !memcmp(p+28,"sup_wpa",8));
        response[20]|=1;
        response[24]=0xe9;
        response[25]=response[26]=response[27]=255;
    } else if(station) {
        static const unsigned cmds[]={262,262,263,134,263,263,263,268,20,22,165,26};
        assert(station<=sizeof cmds/sizeof *cmds);
        assert(p[12]+256U*p[13]==cmds[station-1]);
        if(station==1) response[28]=2;
        if(station==3) assert(p[39]==0x61 && p[40]==0x10 && p[41]==1 && p[44]==64);
        if(station==8) {
            if(fault==6) {
                assert(p[28]==32 && !p[30] && !p[31]);
                for(unsigned i=0;i<32;i++) assert(p[32+i]==(uint8_t)i);
                for(unsigned i=32;i<64;i++) assert(!p[32+i]);
            } else assert(p[28]==8 && p[30]==1);
            if(fault==4) return Q9_SD_TIMEOUT;
        }
        if(station==12) event=1;
        station++;
    } else if(p[12]==6) {
        assert(p[13]==1 && !p[20] && !memcmp(p+28,"ver",4));
        memcpy(response+28,"model version",14);
    } else {
        assert(p[12]==7 && p[13]==1 && p[20]==2 && !memcmp(p+28,"clmload",8));
        if(fault==3 && received==400) return Q9_SD_TIMEOUT;
        assert(p[37]==16 && p[38]==2 && p[39]==0);
        unsigned count=p[40]+256*p[41];
        assert(count==total-48 && count<=400 && count+received<=(r4?7163U:4733U));
        assert(p[36]==(received==0?2:received+count==(r4?7163U:4733U)?4:0));
        assert(!memcmp(p+48,scratch+received,count));
        received+=count;
        response[0]=28;response[1]=0;response[2]=227;response[3]=255;
    }
    if(fault==1) response[2]^=1;
    if(fault==2) response[22]++;
    pending=1;offset=0;
    return 0;
}
int q9_sdio_fifo_read(struct q9_sd *s,unsigned fn,uint32_t a,uint8_t *p,unsigned n)
{
    (void)s;
    assert(fn==2 && a==0x8000 && pending && offset+n<=512);
    memcpy(p,response+offset,n);
    offset+=n;
    if(offset>=response[0]+256U*response[1]) {
        pending=0;
        if(event && event<=3) {
            memset(response,0,sizeof response);
            response[0]=88;response[2]=167;response[3]=255;
            response[5]=1;response[7]=12;response[12]=0x20;
            uint8_t *e=response+16;
            e[12]=0x88;e[13]=0x6c;e[20]=16;e[21]=24;
            e[31]=event==1?16:event==2?46:0;
            e[27]=event==1;e[35]=event==2?6:0;
            event++;pending=1;offset=0;
        }
    }
    return 0;
}
int main(void)
{
    uint8_t buf[64]=" # note\r\na=1 \nb=2";
    assert(brcm_nvram(buf,strlen((char *)buf),sizeof buf)==16);
    assert(!memcmp(buf,"a=1\0b=2\0\0\0\0\0\3\0\xfc\xff",16));
    assert(!brcm_nvram((uint8_t[]){120},1,1));
    struct q9_sd host={.io.millis=ms};
    struct brcm_boot b={.host=&host};
    struct q9_firmware_source src={load,scratch,sizeof scratch};
    assert(brcm_start(&b,&src)==Q9_SD_RESPONSE && !started);
    b.sdio=0x18002000;
    struct brcm_scan scan={.started=ticks};
    assert(brcm_scan_poll(&b,&scan)==BRCM_SCAN_PENDING);
    scan.started=ticks-8000U;
    assert(brcm_scan_poll(&b,&scan)==Q9_SD_TIMEOUT);
    fault=1;
    assert(brcm_control(&b,&src)==Q9_SD_RESPONSE && !b.version[0]);
    fault=2;
    assert(brcm_control(&b,&src)==Q9_SD_RESPONSE && !b.version[0]);
    fault=0;
    station=1;fault=7;b.cr4=1;
    assert(brcm_prepare_station(&b)==Q9_SD_UNSUPPORTED);
    assert(!b.prepared && b.detail==(uint32_t)-23 && station==2);
    b.cr4=0;
    struct q9_wifi_join j,empty={0};
    for(fault=4;fault<=5;fault++) {
        station=1;
        j=(struct q9_wifi_join){.ssid_len=1,.key_len=8,.ssid={1},.key={1}};
        int rc=brcm_join_begin(&b,&j);
        assert(rc==(fault==4?Q9_SD_TIMEOUT:BRCM_PENDING) && !memcmp(&j,&empty,sizeof j));
        unsigned polls=0;
        while(rc==BRCM_PENDING) {
            rc=brcm_join_poll(&b);
            assert(++polls<20000);
        }
        assert(rc==(fault==4?Q9_SD_TIMEOUT:0));
        assert(!b.joining && (fault==4 || polls>0));
        assert(!memcmp(&j,&empty,sizeof j));
    }
    assert(b.link && b.keyed && !b.joining);
    station=1;fault=6;
    j=(struct q9_wifi_join){.ssid_len=1,.key_len=31,.binary_pmk=1};
    assert(brcm_join(&b,&j)==Q9_SD_RANGE && !memcmp(&j,&empty,sizeof j));
    j=(struct q9_wifi_join){.ssid_len=1,.key_len=32,.binary_pmk=1};
    for(unsigned i=0;i<32;i++) j.key[i]=(uint8_t)i;
    assert(!brcm_join(&b,&j) && !memcmp(&j,&empty,sizeof j));
    assert(b.link && b.keyed && !b.joining);
    uint8_t tx[60]={1,2,3},rx[60];
    assert(!brcm_send(&b,tx,sizeof tx));
    assert(brcm_receive(&b,rx,sizeof rx)==60 && !memcmp(tx,rx,sizeof tx));
    station=fault=0;
    puts("PASS simulated WPA2 events, failed key transfer, input clearing and Ethernet");
    assert(brcm_start_chip(&b,&src,0x15284345)==Q9_SD_UNSUPPORTED);
    src.capacity=524288;
    assert(brcm_start_chip(&b,&src,BRCM_43456_ID)==Q9_SD_RANGE);
    dir=getenv("Q9_TEST_BRCM43456_DIR");
    if(dir) {
        src.capacity=sizeof scratch;
        r4=1;
        assert(!brcm_start_begin(&b,&src,BRCM_43456_ID));
        unsigned steps=0;
        int upload_rc;
        do {
            unsigned prior=b.uploaded;
            upload_rc=brcm_start_step(&b,&src);
            assert(b.uploaded>prior && b.uploaded-prior<=8192);
            ++steps;
        } while(upload_rc==BRCM_PENDING);
        assert(!upload_rc && steps>70);
        assert(b.base==0x198000 && b.bytes==sizeof ram && vector && started==1 && ack==1);
        assert(!memcmp(ram,scratch,593869) && !ram[593869]);
        assert(!brcm_control(&b,&src) && b.clm==7163 && received==7163);
        puts("PASS BCM43456 multi-port ROM, halted TCM, vector, mailbox and CLM");
        r4=ioctrl=started=ack=received=0;
        memset(reset,0,sizeof reset);
    }
    dir=getenv("Q9_TEST_BRCM_DIR");
    if(!dir) return 0;
    corrupt=1;
    assert(brcm_start(&b,&src)==Q9_SD_RESPONSE && !started && b.detail==32768);
    corrupt=0;silent=1;
    assert(brcm_start(&b,&src)==Q9_SD_TIMEOUT && started==1 && !ack);
    silent=0;
    assert(!brcm_start(&b,&src) && ack==1 && started==2 && b.mail==0x40008);
    assert(!memcmp(ram,scratch,419798) && !ram[419798] && !ram[419799]);
    fault=3;
    assert(brcm_control(&b,&src)==Q9_SD_TIMEOUT && b.clm==400);
    fault=0;received=0;
    assert(!brcm_control(&b,&src) && !strcmp(b.version,"model version") && b.clm==4733);
    puts("PASS BCM43430 image, readback, startup timeout and simulated SDPCM response");
}
