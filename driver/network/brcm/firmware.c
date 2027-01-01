/* BCM43430 A1 (M3/SOCRAM) and BCM43456 (R4/TCM). No board MMIO here. */
#include "control.h"
#include "q9crc32.h"
#include "q9wifi_files.h"
#ifdef Q9_HOST_WPA
#include "supplicant.h"
#include "q9wifi_profile.h"
#include <string.h>
#endif

#define CC 0x18000000U
#define WINDOW 0x8000U
#define CLOCK 0x1000e
#define F1_MAX 64U
#define IOCTRL 0x408
#define RESET 0x800
/* Firmware events that end an association (besides a link event). */
enum { EVENT_SET_SSID=0, EVENT_DEAUTH=5, EVENT_DEAUTH_IND=6, EVENT_DISASSOC_IND=12,
       EVENT_LINK=16, EVENT_PSK_SUP=46 };
enum { SET_SSID=26, DISASSOC=52, SET_PM=86 };
enum { REASON_LEAVING=3, BEACON_LOSS_SECONDS=4 };
/* SSID record, then BSSID, channel count and an empty channel list. */
enum { SSID_SIZE=36, JOIN_SIZE=SSID_SIZE+16 };
#define TRY(op) do { int result=(op); if(result) return result; } while(0)

static uint32_t time_ms(struct brcm_boot *b)
{
    return b->host->io.millis(b->host->io.context);
}
static void settle(struct brcm_boot *b)
{
    uint32_t t=time_ms(b);
    while((uint32_t)(time_ms(b)-t)<2) {}
}
static void put32(uint8_t *p,uint32_t x)
{
    for(unsigned i=0;i<4;i++) p[i]=(uint8_t)(x>>(8*i));
}
static int select_window(struct brcm_boot *b,uint32_t a)
{
    uint32_t w=a&~(WINDOW-1);
    if(w==b->window) return 0;
    for(unsigned i=0;i<3;i++)
        TRY(q9_sdio_write8(b->host,1,0x1000a+i,w>>(8+8*i)));
    b->window=w;
    return 0;
}
static int get(struct brcm_boot *b,uint32_t a,uint32_t *v)
{
    b->detail=a;
    TRY(select_window(b,a));
    return q9_sdio_read32(b->host,1,WINDOW|(a&(WINDOW-1)),v);
}
static int set(struct brcm_boot *b,uint32_t a,uint32_t v)
{
    uint8_t data[4];
    put32(data,v);
    b->detail=a;
    TRY(select_window(b,a));
    return q9_sdio_write(b->host,1,WINDOW|(a&(WINDOW-1)),data,4);
}

/* Discover register and wrapper bases from the AI enumeration ROM.
 * Only accept 4 KiB aligned addresses in the chip's core aperture. */
static int cores(struct brcm_boot *b)
{
    uint32_t rom,core=0;
    TRY(get(b,CC+0xfc,&rom));
    b->detail=rom;
    if((rom&0xff000fff)!=CC) return Q9_SD_RESPONSE;
    for(unsigned i=0;i<256;i++) {
        uint32_t v;
        TRY(get(b,rom+4*i,&v));
        if((v&15)==15) break;
        if((v&15)==1) {
            core=(v>>8)&0xfff;
            if(++i>=256) return Q9_SD_RESPONSE;
            TRY(get(b,rom+4*i,&v));
            if((v&15)!=1) return Q9_SD_RESPONSE;
        } else if((v&7)==5 && (v&0xff000000)==CC) {
            uint32_t a=v&0xfffff000,kind=v&0xc0;
            if(kind==0 && !(v&0xf00)) {
                if(core==0x829) b->sdio=a;
                if(core==0x80e && !b->base) b->ram=a;
                /* The R4 has multiple descriptors. Keep its first register
                 * aperture and first wrapper, not the secondary ports. */
                if(core==0x83e && b->base && !b->cr4) b->cr4=a;
            } else if(kind==0x80 || kind==0xc0) {
                if(!b->arm && core==(b->base?0x83e:0x82a)) b->arm=a;
                if(core==0x80e) b->ramctl=a;
                if(core==0x812) b->d11=a;
            }
        }
    }
    b->detail=(!!b->arm)|((!!b->ram)<<1)|((!!b->ramctl)<<2)|((!!b->sdio)<<3)|((!!b->d11)<<4);
    if(b->base) return b->arm && b->cr4 && b->sdio && b->d11?0:Q9_SD_UNSUPPORTED;
    return b->detail==31?0:Q9_SD_UNSUPPORTED;
}
static int hold(struct brcm_boot *b,uint32_t ctl,uint32_t flags)
{
    uint32_t v;
    TRY(get(b,ctl+RESET,&v));
    if(!(v&1)) {
        TRY(set(b,ctl+IOCTRL,flags|3));
        settle(b);
        TRY(set(b,ctl+RESET,1));
        settle(b);
        TRY(get(b,ctl+RESET,&v));
    }
    return (v&1)?0:Q9_SD_RESPONSE;
}
static int release(struct brcm_boot *b,uint32_t ctl,uint32_t flags)
{
    TRY(set(b,ctl+IOCTRL,flags|3));
    TRY(set(b,ctl+RESET,0));
    settle(b);
    uint32_t v;
    TRY(get(b,ctl+RESET,&v));
    if(v&1) return Q9_SD_RESPONSE;
    return set(b,ctl+IOCTRL,flags|1);
}
static int passive(struct brcm_boot *b)
{
    if(b->cr4) {
        /* Keep the R4 halted while its TCM is accessible on the backplane. */
        uint32_t info;
        TRY(get(b,b->arm+IOCTRL,&info));
        TRY(hold(b,b->arm,info&0x20));
        TRY(release(b,b->arm,0x20));
        settle(b);
        TRY(get(b,b->arm+IOCTRL,&info));
        if((info&0x21)!=0x21) return Q9_SD_RESPONSE;
        TRY(get(b,b->cr4+4,&info));
        unsigned banks=(info&15)+((info>>4)&15);
        for(unsigned i=0;i<banks;i++) {
            TRY(set(b,b->cr4+0x40,i));
            TRY(get(b,b->cr4+0x44,&info));
            b->bytes+=((info&127)+1)*((info&0x200)?1024:8192);
        }
        TRY(hold(b,b->d11,0x24));
        TRY(set(b,b->d11+IOCTRL,0x05));
        b->detail=b->bytes;
        return b->bytes==0xc8000?0:Q9_SD_UNSUPPORTED;
    }
    TRY(hold(b,b->arm,0));
    TRY(hold(b,b->d11,0));
    TRY(release(b,b->d11,0x20)); /* D11 PHY held in reset */
    TRY(hold(b,b->ramctl,0));
    TRY(release(b,b->ramctl,0));
    uint32_t info;
    TRY(get(b,b->ram,&info));
    unsigned banks=(info>>4)&15;
    for(unsigned i=0;i<banks;i++) {
        TRY(set(b,b->ram+0x10,i));
        TRY(get(b,b->ram+0x40,&info));
        b->bytes+=8192*((info&63)+1);
    }
    b->detail=b->bytes;
    if(banks<4 || b->bytes!=512*1024) return Q9_SD_UNSUPPORTED;
    /* Disable retention on bank 3 for this chip revision. */
    TRY(set(b,b->ram+0x10,3));
    return set(b,b->ram+0x44,0);
}

/* Collapse board text in place to NUL-terminated key=value records,
 * one extra NUL, word padding, then the word count and its complement. */
unsigned brcm_nvram(uint8_t *p,unsigned n,unsigned cap)
{
    if(n>cap) return 0;
    unsigned at=0,out=0;
    while(at<n) {
        unsigned first=at;
        while(at<n && p[at]!='\n' && p[at]!='\r') at++;
        unsigned end=at;
        if(at<n) at++;
        while(first<end && (p[first]==' ' || p[first]=='\t')) first++;
        while(end>first && (p[end-1]==' ' || p[end-1]=='\t')) end--;
        if(first==end || p[first]=='#') continue;
        int eq=0;
        for(unsigned i=first;i<end;i++) {
            if(p[i]<32 || p[i]>126) return 0;
            if(p[i]=='=' && i>first) eq=1;
            p[out++]=p[i];
        }
        if(!eq || out>=cap) return 0;
        p[out++]=0;
    }
    if(!out || cap-out<8 || out>=0x3fffc) return 0;
    do { p[out++]=0; } while(out&3);
    uint32_t words=out/4;
    put32(p+out,words|(~words<<16));
    return out+4;
}

static int upload(struct brcm_boot *b,uint32_t a,const uint8_t *p,unsigned n)
{
    uint8_t verify[F1_MAX];
    if(a>b->bytes || n>b->bytes-a) return Q9_SD_RANGE;
    a+=b->base;
    while(n) {
        unsigned offset=a&(WINDOW-1),size=WINDOW-offset;
        if(size>sizeof verify) size=sizeof verify;
        if(size>n) size=n;
        b->detail=a;
        TRY(select_window(b,a));
        TRY(q9_sdio_write(b->host,1,WINDOW|offset,p,size));
        TRY(q9_sdio_read(b->host,1,WINDOW|offset,verify,size));
        for(unsigned i=0;i<size;i++) if(verify[i]!=p[i]) {
            b->detail=a+i;
            return Q9_SD_RESPONSE;
        }
        p+=size;a+=size;n-=size;
    }
    return 0;
}

static int handshake(struct brcm_boot *b)
{
    b->stage="HT clock";
    TRY(q9_sdio_write8(b->host,1,CLOCK,0x10));
    uint32_t t=time_ms(b);
    for(;;) {
        uint8_t v;
        TRY(q9_sdio_read8(b->host,1,CLOCK,&v));
        b->detail=v;
        if((v&0xc0)==0xc0) break;
        if((uint32_t)(time_ms(b)-t)>=1500) return Q9_SD_TIMEOUT;
    }
    TRY(q9_sdio_write8(b->host,1,CLOCK,0x12));
    b->stage="function 2";
    TRY(set(b,b->sdio+0x48,4U<<16)); /* SDPCM host version */
    TRY(q9_sdio_write8(b->host,0,0x210,0));
    TRY(q9_sdio_write8(b->host,0,0x211,2));
    TRY(q9_sdio_enable(b->host,2));
    TRY(set(b,b->sdio+0x24,0x200000f0));
    b->stage="mailbox";
    t=time_ms(b);
    do {
        uint32_t status;
        TRY(get(b,b->sdio+0x20,&status));
        b->detail=status;
        if(status&0x80) {
            TRY(get(b,b->sdio+0x4c,&b->mail));
            TRY(set(b,b->sdio+0x20,0x80));
            TRY(set(b,b->sdio+0x40,2));
            if(b->mail&0x10) return Q9_SD_RESPONSE;
            if(b->mail&0x0a)
                return ((b->mail>>16)&255)==4?0:Q9_SD_UNSUPPORTED;
        }
        settle(b);
    } while((uint32_t)(time_ms(b)-t)<3000);
    return Q9_SD_TIMEOUT;
}

int brcm_start(struct brcm_boot *b,const struct q9_firmware_source *src)
{
    return brcm_start_chip(b,src,0x1541a9a6);
}

int brcm_start_chip(struct brcm_boot *b,const struct q9_firmware_source *src,uint32_t chip)
{
    TRY(brcm_start_begin(b,src,chip));
    int rc;
    do rc=brcm_start_step(b,src); while(rc==BRCM_PENDING);
    return rc;
}

int brcm_start_begin(struct brcm_boot *b,const struct q9_firmware_source *src,uint32_t chip)
{
    struct q9_sd *host=b->host;
    int r4=chip==BRCM_43456_ID;
    *b=(struct brcm_boot){.host=host,.window=UINT32_MAX,.stage="scratch"};
    if(!r4 && chip!=0x1541a9a6) return Q9_SD_UNSUPPORTED;
    unsigned capacity=r4?BRCM_43456_SCRATCH:512*1024,limit=capacity-32768;
    if(!src || !src->read || !src->scratch || src->capacity<capacity) return Q9_SD_RANGE;
    uint8_t *fw=src->scratch,*nv=fw+limit;
    b->base=r4?0x198000:0;
    b->stage="firmware";
    unsigned n=src->read(r4?Q9_43456_FW:"SYS/WIFI/brcmfmac43430-sdio.bin",fw,limit);
    b->detail=n;
    if(n!=(r4?Q9_43456_FW_SIZE:419798U) || q9_crc32(fw,n)!=(r4?0xb8be1a37U:0x6e78f897U)) return Q9_SD_RESPONSE;
    while(n&3) fw[n++]=0;
    b->stage="board settings";
    unsigned m=src->read(r4?Q9_43456_NV:
        "SYS/WIFI/brcmfmac43430-sdio.raspberrypi,model-zero-w.txt",nv,32768);
    b->detail=m;
    if(m!=(r4?Q9_43456_NV_SIZE:874U) || q9_crc32(nv,m)!=(r4?0xc7d8b27aU:0xb3eb4622U)) return Q9_SD_RESPONSE;
    m=brcm_nvram(nv,m,32768);
    if(!m) return Q9_SD_RESPONSE;
    b->stage="enumeration";
    /* F1 has a smaller byte-count limit than the F2 network FIFO. */
    TRY(q9_sdio_write8(host,0,0x110,F1_MAX));
    TRY(q9_sdio_write8(host,0,0x111,0));
    TRY(q9_sdio_default_speed(host));
    TRY(cores(b));
    b->stage=r4?"R4 TCM":"SOCRAM";
    TRY(passive(b));
    b->stage="firmware readback";
    b->fw_size=n;
    b->nv_size=m;
    return 0;
}

int brcm_start_step(struct brcm_boot *b,const struct q9_firmware_source *src)
{
    int r4=b->base!=0;
    unsigned capacity=r4?BRCM_43456_SCRATCH:512*1024;
    if(!src || !src->scratch || src->capacity<capacity || b->uploaded>=b->fw_size)
        return Q9_SD_RANGE;
    uint8_t *fw=src->scratch;
    unsigned n=b->fw_size-b->uploaded;
    if(n>8192) n=8192;
    TRY(upload(b,b->uploaded,fw+b->uploaded,n));
    b->uploaded+=n;
    if(b->uploaded<b->fw_size) return BRCM_PENDING;
    b->stage="NVRAM readback";
    TRY(upload(b,b->bytes-b->nv_size,fw+capacity-32768,b->nv_size));
    b->stage=r4?"R4 start":"M3 start";
    TRY(set(b,b->sdio+0x20,0xffffffff));
    if(r4) {
        TRY(set(b,0,le32(fw)));
        TRY(hold(b,b->arm,0x20));
    }
    TRY(release(b,b->arm,0));
    return handshake(b);
}

#include "scan.h"
static int receive_frame(struct brcm_boot *b,uint8_t *p,unsigned *size)
{
    *size=0;
    uint32_t status;
    TRY(get(b,b->sdio+0x20,&status));
    b->detail=status;
    if(status&0x40) TRY(set(b,b->sdio+0x20,0x40));
    else if(!b->drain) return 0;
    TRY(select_window(b,CC));
    TRY(q9_sdio_fifo_read(b->host,2,WINDOW,p,64));
    b->detail=le32(p);
    if(!b->detail) { b->drain=0;return 0; }
    unsigned n=frame_length(p);
    if(!n) return Q9_SD_RESPONSE;
    unsigned padded=(n+3)&~3U;
    for(unsigned at=64;at<padded;) {
        unsigned amount=padded-at;
        if(amount>512) amount=512;
        TRY(q9_sdio_fifo_read(b->host,2,WINDOW,p+at,amount));
        at+=amount;
    }
    b->drain=(p[5]&15)!=0;
    *size=n;
    return 0;
}

/* BDC event frames can arrive before the SET_SSID command reply. */
static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];
}
static void station_event(struct brcm_boot *b,const uint8_t *p,unsigned n)
{
    if(n<4 || (p[0]>>4)!=2) return;
    unsigned off=4+4U*p[3];
    if(n<off+72) return;
    p+=off;
    if(p[12]!=0x88 || p[13]!=0x6c || p[19] || p[20]!=16 || p[21]!=24) return;
    uint32_t type=be32(p+28),status=be32(p+32);
    if(type==EVENT_LINK) {
        b->link=!status && (p[27]&1);
        if(!b->link) b->keyed=0;
    } else if(type==EVENT_DEAUTH || type==EVENT_DEAUTH_IND || type==EVENT_DISASSOC_IND) {
        /* Rejected during the handshake: do not wait for the join timeout. */
        if(b->joining && b->link) b->join_status=type;
        b->link=b->keyed=0;
    } else if(type==EVENT_PSK_SUP) {
#ifdef Q9_HOST_WPA
        if(b->supplicant) return;
#endif
        b->auth_status=status;
        b->keyed=status==6;
    } else if(type==EVENT_SET_SSID) b->join_status=status;
}

/* A survey shares the event channel with the association. */
static void survey_event(struct brcm_boot *b,const uint8_t *p,unsigned n)
{
    struct brcm_scan *s=b->survey;
    if(!s || s->complete || !brcm_scan_event(s,p,n)) return;
    /* A damaged record is skipped. A refused or aborted search is over. */
    if(s->status && s->status!=8) s->complete=1;
}
static int transaction(struct brcm_boot *b,uint8_t *p,unsigned size,uint32_t cmd,
                       uint8_t **reply,unsigned *length)
{
    unsigned total=PAYLOAD+size;
    if(total>512) return Q9_SD_RANGE;
    put32(p,total|(~total<<16));
    put32(p+4,(b->sequence&255)|(SDPCM_HEADER<<24));
    put32(p+8,0);
    put32(p+12,cmd);
    put32(p+16,size);
    put32(p+20,(++b->sequence<<16)|((cmd==GET_VAR || cmd==GET_BSSID)?0:2));
    put32(p+24,0);
    TRY(select_window(b,CC));
    TRY(q9_sdio_fifo_write(b->host,2,WINDOW,p,(total+3)&~3U));
    uint32_t start=time_ms(b);
    do {
        unsigned n;
        TRY(receive_frame(b,p,&n));
        if(!n) { settle(b);continue; }
        if((p[5]&15)!=0) {
            if((p[5]&15)==1) {
                if(b->joining || b->keyed) station_event(b,p+p[7],n-p[7]);
                survey_event(b,p+p[7],n-p[7]);
            }
            continue;
        }
        return control_reply(b,p,n,cmd,reply,length);
    } while((uint32_t)(time_ms(b)-start)<1500);
    return Q9_SD_TIMEOUT;
}

int brcm_control(struct brcm_boot *b,const struct q9_firmware_source *src)
{
    uint8_t frame[FRAME_MAX]={0},*out=frame+PAYLOAD,*reply;
    unsigned len;
    b->stage="version query";
    TRY(q9_sdio_write8(b->host,1,0x10008,8));
    out[0]='v';out[1]='e';out[2]='r';
    TRY(transaction(b,frame,320,GET_VAR,&reply,&len));
    unsigned i=0;
    while(i<len && reply[i]>=32 && reply[i]<127 && i<sizeof b->version-1) {
        b->version[i]=(char)reply[i];
        i++;
    }
    b->version[i]=0;
    if(!i) return Q9_SD_RESPONSE;
    b->stage="CLM file";
    unsigned size=src->read(b->cr4?Q9_43456_CLM:"SYS/WIFI/brcmfmac43430-sdio.clm_blob",src->scratch,src->capacity);
    b->detail=size;
    if(size!=(b->cr4?Q9_43456_CLM_SIZE:4733U) || q9_crc32(src->scratch,size)!=(b->cr4?0x7ae72ab7U:0x42c0c073U)) return Q9_SD_RESPONSE;
    b->stage="CLM upload";
    for(unsigned at=0;at<size;) {
        unsigned n=size-at;
        if(n>400) n=400;
        unsigned flags=0x1000|(at==0?2:0)|(at+n==size?4:0);
        for(unsigned j=0;j<8;j++) out[j]=(uint8_t)"clmload"[j];
        put32(out+8,flags|(2U<<16));
        put32(out+12,n);
        put32(out+16,0);
        for(unsigned j=0;j<n;j++) out[20+j]=src->scratch[at+j];
        for(unsigned j=n;j%4;j++) out[20+j]=0;
        TRY(transaction(b,frame,20+n,SET_VAR,&reply,&len));
        at+=n;
        b->clm=at;
    }
    return 0;
}

static int scan_start(struct brcm_boot *b,struct brcm_scan *scan,int beside)
{
    uint8_t frame[FRAME_MAX]={0},*out=frame+PAYLOAD,*reply;
    unsigned len;
    enum { SYNC=0x5139, SYNC_BESIDE=0x6000 };
    *scan=(struct brcm_scan){.sync=beside?SYNC_BESIDE|(b->sequence&0xfff):SYNC};
    b->stage="event mask";
    for(unsigned i=0;i<11;i++) out[i]="event_msgs"[i];
    TRY(transaction(b,frame,128,GET_VAR,&reply,&len));
    if(len<16) return Q9_SD_RESPONSE;
    uint8_t mask[16];
    for(unsigned i=0;i<16;i++) mask[i]=reply[i];
    mask[BRCM_ESCAN_EVENT/8]|=1U<<(BRCM_ESCAN_EVENT%8);
    for(unsigned i=0;i<11;i++) out[i]="event_msgs"[i];
    for(unsigned i=0;i<16;i++) out[11+i]=mask[i];
    out[27]=0;
    TRY(transaction(b,frame,27,SET_VAR,&reply,&len));
    if(!beside) {
        b->stage="interface up";
        put32(out,0);
        TRY(transaction(b,frame,4,WLC_UP,&reply,&len));
    }
    b->stage="passive scan";
    for(unsigned i=0;i<80;i++) out[i]=0;
    for(unsigned i=0;i<6;i++) out[i]="escan"[i];
    put32(out+6,1); /* escan version 1 */
    put32(out+10,1U|((uint32_t)scan->sync<<16));
    uint8_t *params=out+14;
    for(unsigned i=36;i<42;i++) params[i]=255;
    params[42]=2; /* any BSS */
    params[43]=1; /* passive only */
    for(unsigned i=44;i<60;i++) params[i]=255; /* firmware dwell defaults */
    scan->started=time_ms(b);
    if(beside) b->survey=scan; /* results can overtake the reply */
    TRY(transaction(b,frame,78,SET_VAR,&reply,&len));
    b->stage="scan events";
    return 0;
}
int brcm_scan_begin(struct brcm_boot *b,struct brcm_scan *scan)
{
    b->survey=0;
    return scan_start(b,scan,0);
}
int brcm_survey_begin(struct brcm_boot *b,struct brcm_scan *scan)
{
    b->survey=0;
    int rc=scan_start(b,scan,1);
    if(rc) b->survey=0;
    return rc;
}
int brcm_survey_poll(struct brcm_boot *b,struct brcm_scan *scan)
{
    /* Without an association nobody else empties the queue. */
    if(!(b->link && b->keyed) && !b->joining) for(unsigned i=0;i<8 && !scan->complete;i++) {
        uint8_t frame[FRAME_MAX]={0};
        unsigned n;
        TRY(receive_frame(b,frame,&n));
        if(!n) break;
        if((frame[5]&15)==1) survey_event(b,frame+frame[7],n-frame[7]);
    }
    int rc=BRCM_SCAN_PENDING;
    if(scan->complete) rc=scan->status?Q9_SD_RESPONSE:0;
    else if((uint32_t)(time_ms(b)-scan->started)>=BRCM_SURVEY_LIMIT) rc=Q9_SD_TIMEOUT;
    if(rc!=BRCM_SCAN_PENDING) b->survey=0;
    return rc;
}

int brcm_scan_poll(struct brcm_boot *b,struct brcm_scan *scan)
{
    uint8_t frame[FRAME_MAX]={0};
    for(unsigned i=0;i<8;i++) {
        if((uint32_t)(time_ms(b)-scan->started)>=8000) return Q9_SD_TIMEOUT;
        unsigned n;
        TRY(receive_frame(b,frame,&n));
        if(!n) break;
        if((frame[5]&15)!=1) continue;
        TRY(brcm_scan_event(scan,frame+frame[7],n-frame[7]));
        if(scan->complete) return 0;
    }
    return BRCM_SCAN_PENDING;
}

int brcm_passive_scan(struct brcm_boot *b,struct brcm_scan *scan)
{
    TRY(brcm_scan_begin(b,scan));
    int rc;
    while((rc=brcm_scan_poll(b,scan))==BRCM_SCAN_PENDING) settle(b);
    return rc;
}

/* Keep all credential-bearing transactions in one caller-owned buffer. */
static int issue(struct brcm_boot *b,uint8_t *p,unsigned cmd,unsigned n)
{
    uint8_t *reply;
    unsigned length;
    return transaction(b,p,n,cmd,&reply,&length);
}
static int setting(struct brcm_boot *b,uint8_t *p,const char *name,uint32_t value)
{
    b->stage=name;
    unsigned i=0;
    while(name[i]) { p[PAYLOAD+i]=name[i];i++; }
    p[PAYLOAD+i++]=0;
    if(!b->cr4) {
        put32(p+PAYLOAD+i,0); /* bsscfg index */
        i+=4;
    }
    put32(p+PAYLOAD+i,value);
    for(unsigned j=i+4;j&3;j++) p[PAYLOAD+j]=0;
    return issue(b,p,SET_VAR,i+4);
}
#ifdef Q9_HOST_WPA
/* The firmware may refuse a tuning request. Only a dead bus is an error. */
static int optional(int rc) { return rc==Q9_SD_RESPONSE?0:rc; }
#endif
static int prepare_station(struct brcm_boot *b,uint8_t *p)
{
    uint8_t *out=p+PAYLOAD,*reply;
    unsigned n;
    b->stage="station address";
    for(unsigned i=0;i<14;i++) out[i]="cur_etheraddr"[i];
    TRY(transaction(b,p,32,GET_VAR,&reply,&n));
    if(n<6 || (reply[0]&1)) return Q9_SD_RESPONSE;
    unsigned any=0;
    for(unsigned i=0;i<6;i++) { b->mac[i]=reply[i];any|=reply[i]; }
    if(!any) return Q9_SD_RESPONSE;

    if(b->cr4) {
        /* Check firmware supplicant support before prompting for a key. */
        b->stage="sup_wpa query";
        for(unsigned i=0;i<8;i++) out[i]="sup_wpa"[i];
        int rc=transaction(b,p,8,GET_VAR,&reply,&n);
        if(rc==Q9_SD_RESPONSE && b->detail==(uint32_t)-23) {
#ifdef Q9_HOST_WPA
            if(b->supplicant) goto host_wpa;
#endif
            b->stage="firmware WPA offload unsupported";
            return Q9_SD_UNSUPPORTED;
        }
        if(rc) return rc;
        if(n<4) return Q9_SD_RESPONSE;
    }
#ifdef Q9_HOST_WPA
    b->supplicant=NULL;
host_wpa:
#endif
    b->stage="station events";
    for(unsigned i=0;i<11;i++) out[i]="event_msgs"[i];
    TRY(transaction(b,p,128,GET_VAR,&reply,&n));
    if(n<16) return Q9_SD_RESPONSE;
    uint8_t mask[16];
    for(unsigned i=0;i<16;i++) mask[i]=reply[i];
    static const uint8_t events[]={EVENT_SET_SSID,EVENT_DEAUTH,EVENT_DEAUTH_IND,
        EVENT_DISASSOC_IND,EVENT_LINK,EVENT_PSK_SUP};
    for(unsigned i=0;i<sizeof events;i++) mask[events[i]/8]|=1U<<(events[i]%8);
    for(unsigned i=0;i<11;i++) out[i]="event_msgs"[i];
    for(unsigned i=0;i<16;i++) out[11+i]=mask[i];
    out[27]=0;
    TRY(issue(b,p,SET_VAR,27));
    b->stage="CCMP";
    put32(out,4);TRY(issue(b,p,134,4));
#ifdef Q9_HOST_WPA
    if(b->supplicant) {
        b->stage="WPA2 RSN element";
        memcpy(out,"wpaie",6);
        memcpy(out+6,q9_wpa_rsn,22);
        TRY(issue(b,p,SET_VAR,28));
        /* A handshake is tied to one access point. Several with the same name
         * would let the firmware move on its own and lose the keys, so Q9
         * chooses the access point and joins again when the link is gone. */
        TRY(optional(setting(b,p,"roam_off",1)));
        TRY(optional(setting(b,p,"bcn_timeout",BEACON_LOSS_SECONDS)));
        /* Stay awake: a sleeping station answers broadcast ARP late or never. */
        b->stage="power mode";
        put32(out,0);TRY(optional(issue(b,p,SET_PM,4)));
        return 0;
    }
#endif
    if(b->cr4) {
        TRY(setting(b,p,"sup_wpa",1));
    } else {
        TRY(setting(b,p,"bsscfg:sup_wpa",1));
        TRY(setting(b,p,"bsscfg:sup_wpa2_eapver",UINT32_MAX));
        TRY(setting(b,p,"bsscfg:sup_wpa_tmo",5000));
    }
    settle(b);
    return 0;
}
int brcm_leave(struct brcm_boot *b)
{
    uint8_t frame[FRAME_MAX]={0};
    b->stage="leaving";
    put32(frame+PAYLOAD,REASON_LEAVING);
    int rc=issue(b,frame,DISASSOC,12);
    b->link=b->keyed=0;
    return rc==Q9_SD_RESPONSE?0:rc; /* nothing to leave */
}
int brcm_prepare_station(struct brcm_boot *b)
{
    uint8_t frame[FRAME_MAX]={0};
    b->prepared=0;
    int rc=prepare_station(b,frame);
    if(!rc) b->prepared=1;
    return rc;
}
static int send_frame(struct brcm_boot *,const uint8_t *,unsigned);
#ifdef Q9_HOST_WPA
static int install_key(struct brcm_boot *b,uint8_t *frame,int group)
{
    struct q9_wpa *s=b->supplicant;
    uint8_t *out=frame+PAYLOAD,*k=out+9;
    b->stage=group?"group key":"pairwise key";
    memcpy(out,"wsec_key",9);
    memset(k,0,167);
    put32(k,group?s->gtk_index:0);
    put32(k+4,16);
    memcpy(k+8,group?s->gtk:s->ptk+32,16);
    put32(k+112,4); /* AES-CCMP */
    if(group) {
        put32(k+116,2); /* primary */
        put32(k+132,1);
        memcpy(k+140,s->rsc+2,4);
        memcpy(k+144,s->rsc,2);
    } else memcpy(k+156,s->ap,6);
    int rc=issue(b,frame,SET_VAR,9+164);
    q9_clear_private(frame,FRAME_MAX);
    return rc;
}
static int eapol(struct brcm_boot *b,uint8_t *frame,unsigned size)
{
    struct q9_wpa *s=b->supplicant;
    uint8_t *bdc=frame+frame[7];
    unsigned n=size-frame[7];
    if(n<4 || (bdc[0]>>4)!=2) return 0;
    unsigned offset=4+4U*bdc[3];
    if(n<offset+113) return 0;
    uint8_t *f=bdc+offset;
    if(f[12]!=0x88 || f[13]!=0x8e || memcmp(f,b->mac,6)) return 0;
    if(s->phase==WPA_WAIT_M1) {
        /* Bind the exchange to the actual association, even on a multi-AP SSID. */
        uint8_t *reply;
        unsigned len;
        if(n-offset>sizeof s->plain) return 0;
        memcpy(s->plain,f,n-offset);
        b->stage="associated AP";
        memset(frame+PAYLOAD,0,8);
        TRY(transaction(b,frame,6,GET_BSSID,&reply,&len));
        if(len<6 || (reply[0]&1)) return Q9_SD_RESPONSE;
        memcpy(s->ap,reply,6);
        f=s->plain;
    }
    b->stage=s->phase==WPA_WAIT_M1?"WPA2 M1":"WPA2 M3";
    int complete=s->phase==WPA_COMPLETE;
    int reply=q9_wpa_input(s,f,n-offset);
    if(reply<0) return Q9_SD_RESPONSE;
    if(!reply) return 0;
    b->stage=s->phase==WPA_COMPLETE?"WPA2 M4":"WPA2 M2";
    TRY(send_frame(b,s->response,reply));
    if(s->phase==WPA_COMPLETE) {
        /* Never reset a pairwise key that is already in use. */
        if(!complete) TRY(install_key(b,frame,0));
        if(s->fresh) TRY(install_key(b,frame,1));
        b->keyed=1;
    } else b->stage="waiting for WPA2 M3";
    return 0;
}
#endif
static int associate(struct brcm_boot *b,uint8_t *p,struct q9_wifi_join *j)
{
    if(!j->ssid_len || j->ssid_len>32 || j->binary_pmk>1 ||
       (j->binary_pmk ? j->key_len!=32 : (j->key_len<8 || j->key_len>63)))
        return Q9_SD_RANGE;
    if(!b->prepared) TRY(prepare_station(b,p));
    b->prepared=0;
    uint8_t *out=p+PAYLOAD;
#ifdef Q9_HOST_WPA
    if(b->supplicant) {
        b->stage="WPA2 key derivation";
        uint8_t nonce[32];
        memcpy(nonce,b->supplicant->snonce,32);
        int rc=q9_wpa_init(b->supplicant,j,b->mac,nonce);
        q9_clear_private(nonce,32);
        if(rc) return Q9_SD_RESPONSE;
    } else
#endif
    {
        b->stage="supplicant key";
        /* WSEC_PASSPHRASE is clear for a raw 256-bit PMK. */
        put32(out,(j->binary_pmk?0U:0x10000U)|j->key_len);
        for(unsigned i=0;i<64;i++) out[4+i]=i<j->key_len?j->key[i]:0;
        q9_clear_private(j->key,sizeof j->key);
        int rc=issue(b,p,268,68);
        q9_clear_private(p,FRAME_MAX);
        if(rc) return rc;
    }
    b->stage="station mode";
    put32(out,1);TRY(issue(b,p,20,4)); /* SET_INFRA */
    put32(out,0);TRY(issue(b,p,22,4)); /* SET_AUTH */
    b->stage="WPA2 personal";
    put32(out,0x80);TRY(issue(b,p,165,4));
    b->stage="association";
    put32(out,j->ssid_len);
    for(unsigned i=0;i<32;i++) out[4+i]=i<j->ssid_len?j->ssid[i]:0;
    unsigned chosen=0;
    for(unsigned i=0;i<JOIN_SIZE-SSID_SIZE;i++) out[SSID_SIZE+i]=0;
    for(unsigned i=0;i<6;i++) {
        chosen|=out[SSID_SIZE+i]=b->target[i];
        b->target[i]=0;
    }
    b->link=b->keyed=0;
    b->auth_status=b->join_status=UINT32_MAX;
    b->joining=1;
    TRY(issue(b,p,SET_SSID,chosen?JOIN_SIZE:SSID_SIZE));
    b->join_started=time_ms(b);
    return 0;
}

static int association_events(struct brcm_boot *b,uint8_t *p)
{
    for(unsigned batch=0;batch<8;batch++) {
        if((uint32_t)(time_ms(b)-b->join_started)>=18000) return Q9_SD_TIMEOUT;
        unsigned n;
        if(b->link && b->keyed && b->join_status==0) return 0;
        if(b->join_status!=UINT32_MAX && b->join_status) return Q9_SD_RESPONSE;
        TRY(receive_frame(b,p,&n));
        if(!n) break;
        if((p[5]&15)==1) station_event(b,p+p[7],n-p[7]);
#ifdef Q9_HOST_WPA
        else if((p[5]&15)==2 && b->supplicant) TRY(eapol(b,p,n));
        if(b->supplicant && b->link && b->supplicant->phase==WPA_WAIT_M1)
            b->stage="waiting for WPA2 M1";
#endif
    }
    return BRCM_PENDING;
}

int brcm_join(struct brcm_boot *b,struct q9_wifi_join *j)
{
    return brcm_join_profile(b,j,NULL);
}

static int join_finish(struct brcm_boot *b,int rc)
{
#ifdef Q9_HOST_WPA
    /* Group key updates and a repeated M3 need the session keys. */
    if(rc && b->supplicant) {
        q9_clear_private(b->supplicant,sizeof *b->supplicant);
        b->supplicant=NULL;
    }
#endif
    b->joining=0;
    if(rc) b->link=b->keyed=0;
    return rc;
}

int brcm_join_begin(struct brcm_boot *b,struct q9_wifi_join *j)
{
    uint8_t frame[FRAME_MAX]={0};
    int rc=associate(b,frame,j);
    q9_clear_private(frame,sizeof frame);
    q9_clear_private(j,sizeof *j);
    return rc ? join_finish(b,rc) : BRCM_PENDING;
}

int brcm_join_poll(struct brcm_boot *b)
{
    if(!b->joining) return Q9_SD_RANGE;
    uint8_t frame[FRAME_MAX]={0};
    int rc=association_events(b,frame);
    q9_clear_private(frame,sizeof frame);
    return rc==BRCM_PENDING ? rc : join_finish(b,rc);
}

int brcm_join_profile(struct brcm_boot *b,struct q9_wifi_join *j,uint8_t *profile)
{
    uint8_t frame[FRAME_MAX]={0};
    int rc=associate(b,frame,j);
    if(!rc) {
        while((rc=association_events(b,frame))==BRCM_PENDING) settle(b);
    }
    if(!rc && profile) {
#ifdef Q9_HOST_WPA
        if(!b->supplicant || !q9_profile_pack(profile,j->ssid,j->ssid_len,b->supplicant->pmk))
#endif
            rc=Q9_SD_UNSUPPORTED;
    }
    q9_clear_private(frame,sizeof frame);
    q9_clear_private(j,sizeof *j);
    return join_finish(b,rc);
}

#ifdef Q9_HOST_WPA
/* Answer key frames of the running association. p owns the buffer behind f. */
static int rekey(struct brcm_boot *b,uint8_t *p,uint8_t *f,unsigned n)
{
    int reply=q9_wpa_input(b->supplicant,f,n);
    if(reply<=0) return 0;
    int rc=send_frame(b,b->supplicant->response,reply);
    if(!rc && b->supplicant->fresh) rc=install_key(b,p,1);
    /* Without the current group key every broadcast is lost. Join again. */
    if(rc) b->link=b->keyed=0;
    return rc;
}
#endif
/* Short Ethernet frames over SDPCM channel 2. The two alignment bytes
 * after the SDPCM header align the IPv4 header to a word boundary. */
int brcm_send(struct brcm_boot *b,const uint8_t *data,unsigned n)
{
    if(!b->keyed || !b->link) return Q9_SD_RESPONSE;
    return send_frame(b,data,n);
}
static int send_frame(struct brcm_boot *b,const uint8_t *data,unsigned n)
{
    if(n<14 || n>494) return Q9_SD_RANGE;
    uint8_t p[512]={0};
    unsigned size=18+n;
    put32(p,size|(~size<<16));
    p[4]=b->sequence++;p[5]=2;p[7]=14;p[14]=0x20;
    for(unsigned i=0;i<n;i++) p[18+i]=data[i];
    TRY(select_window(b,CC));
    return q9_sdio_fifo_write(b->host,2,WINDOW,p,(size+3)&~3U);
}
int brcm_receive(struct brcm_boot *b,uint8_t *data,unsigned capacity)
{
    if(!b->link || !b->keyed) return Q9_SD_RESPONSE;
    uint8_t p[FRAME_MAX];
    unsigned n;
    TRY(receive_frame(b,p,&n));
    if(!n) return 0;
    uint8_t *bdc=p+p[7];
    n-=p[7];
    if((p[5]&15)==1) {
        station_event(b,bdc,n);
        survey_event(b,bdc,n);
    }
    if((p[5]&15)!=2 || n<4 || (bdc[0]>>4)!=2) return 0;
    unsigned offset=4+4U*bdc[3];
    if(n<offset+14 || n-offset>capacity) return 0;
#ifdef Q9_HOST_WPA
    uint8_t *f=bdc+offset;
    if(f[12]==0x88 && f[13]==0x8e) return b->supplicant?rekey(b,p,f,n-offset):0;
#endif
    for(unsigned i=0;i<n-offset;i++) data[i]=bdc[offset+i];
    return (int)(n-offset);
}
