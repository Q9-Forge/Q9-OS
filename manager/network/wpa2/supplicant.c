#include "supplicant.h"
#include <string.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/hmac.h>
#include <wolfssl/wolfcrypt/pwdbased.h>
#include <wolfssl/wolfcrypt/aes.h>

const uint8_t q9_wpa_rsn[22]={48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};

static unsigned be(const uint8_t *p) { return 256U*p[0]+p[1]; }
static void put(uint8_t *p,unsigned n) { p[0]=n>>8;p[1]=n; }
static int mac(const uint8_t *key,unsigned len,const uint8_t *msg,unsigned n,uint8_t *out,unsigned take)
{
    Hmac h;
    uint8_t digest[20];
    if(wc_HmacInit(&h,NULL,INVALID_DEVID)) return -1;
    int rc=wc_HmacSetKey(&h,WC_SHA,key,len) || wc_HmacUpdate(&h,msg,n) || wc_HmacFinal(&h,digest);
    if(!rc) memcpy(out,digest,take);
    wc_HmacFree(&h);
    q9_clear_private(&h,sizeof h);
    q9_clear_private(digest,sizeof digest);
    return rc?-1:0;
}
int q9_wpa_init(struct q9_wpa *s,struct q9_wifi_join *j,const uint8_t *sta,const uint8_t *nonce)
{
    q9_clear_private(s,sizeof *s);
    if(!j->ssid_len || j->ssid_len>32 || !memcmp(nonce,(uint8_t[32]){0},32)) return -1;
    memcpy(s->sta,sta,6);
    memcpy(s->snonce,nonce,32);
    int rc=-1;
    if(j->binary_pmk==1 && j->key_len==32) {
        memcpy(s->pmk,j->key,32);rc=0;
    } else if(!j->binary_pmk && j->key_len>=8 && j->key_len<=63)
        rc=wc_PBKDF2(s->pmk,j->key,j->key_len,j->ssid,j->ssid_len,4096,32,WC_SHA);
    q9_clear_private(j->key,sizeof j->key);
    return rc;
}
static void pair(uint8_t *out,const uint8_t *a,const uint8_t *b,unsigned n)
{
    int first=memcmp(a,b,n)<0;
    memcpy(out,first?a:b,n);memcpy(out+n,first?b:a,n);
}
static int derive(struct q9_wpa *s)
{
    uint8_t buf[100]="Pairwise key expansion";
    pair(buf+23,s->sta,s->ap,6);
    pair(buf+35,s->snonce,s->anonce,32);
    for(unsigned i=0;i<3;i++) {
        buf[99]=i;
        if(mac(s->pmk,32,buf,sizeof buf,s->ptk+i*20,i==2?8:20)) return -1;
    }
    return 0;
}
/* The RSN element must accompany the pairwise exchange. Group updates carry
 * only the key. */
static int keys(struct q9_wpa *s,const uint8_t *encrypted,unsigned n,int group)
{
    if(n<24 || n>sizeof s->plain || n%8) return -1;
    int len=wc_AesKeyUnWrap(s->ptk+16,16,encrypted,n,s->plain,sizeof s->plain,NULL);
    if(len!=(int)n-8) return -1;
    int found=0,rsn=group;
    uint8_t index=0;
    const uint8_t *gtk=s->plain;
    for(int at=0;at<len;) {
        const uint8_t *e=s->plain+at;
        if(e[0]==221 && (len-at==1 || !e[1])) break;
        if(len-at<2 || e[1]>len-at-2) return -1;
        if(e[0]==48) {
            /* Require CCMP group, CCMP pairwise and PSK among the AP suites. */
            if((rsn && !group) || e[1]<18 || memcmp(e+2,q9_wpa_rsn+2,6)) return -1;
            unsigned off=8,end=2+e[1];
            for(unsigned k=0;k<2;k++) {
                if(off+2>end) return -1;
                unsigned count=e[off]+256U*e[off+1],ok=0;
                off+=2;
                if(count>(end-off)/4) return -1;
                while(count--) {
                    if(!memcmp(e+off,q9_wpa_rsn+(k?16:10),4)) ok=1;
                    off+=4;
                }
                if(!ok) return -1;
            }
            rsn=1;
        }
        if(e[0]==221 && e[1]==22 && !memcmp(e+2,"\x00\x0f\xac\x01",4)) {
            if(found) return -1;
            index=e[6]&3;gtk=e+8;found=1;
        }
        at+=2+e[1];
    }
    if(!found || !rsn) return -1;
    s->fresh=s->phase!=WPA_COMPLETE || index!=s->gtk_index || memcmp(gtk,s->gtk,16);
    s->gtk_index=index;
    memcpy(s->gtk,gtk,16);
    return 0;
}
enum { INFO_M1=0x008a, INFO_M3=0x13ca, INFO_GROUP=0x1382 };
int q9_wpa_input(struct q9_wpa *s,uint8_t *f,unsigned n)
{
    s->fresh=0;
    if(n<113 || memcmp(f,s->sta,6) || memcmp(f+6,s->ap,6) || be(f+12)!=0x888e) return 0;
    uint8_t *p=f+14;
    unsigned size=4+be(p+2),info=be(p+5);
    if((p[0]!=1 && p[0]!=2) || p[1]!=3 || p[4]!=2 || size>n-14 ||
       size!=99+be(p+97)) return 0;
    int first=info==INFO_M1,group=info==INFO_GROUP;
    if(!first && !group && info!=INFO_M3) return 0;
    /* Access points may leave the key length of a group message at zero. */
    if(be(p+7)!=16 && !(group && !be(p+7))) return 0;
    int cmp=memcmp(p+9,s->replay,8);
    if(first) {
        if(s->phase==WPA_COMPLETE || (s->phase==WPA_WAIT_M3 &&
            (cmp<0 || memcmp(p+17,s->anonce,32)))) return 0;
        memcpy(s->anonce,p+17,32);
        if(derive(s)) return -1;
    } else {
        int joined=s->phase==WPA_COMPLETE;
        if(cmp<=0) return 0;
        if(group?!joined:s->phase==WPA_WAIT_M1 || memcmp(p+17,s->anonce,32)) return 0;
        uint8_t received[16],expected[16];
        memcpy(received,p+81,16);memset(p+81,0,16);
        if(mac(s->ptk,16,p,size,expected,16)) return -1;
        volatile unsigned diff=0;
        for(unsigned i=0;i<16;i++) diff|=expected[i]^received[i];
        /* Once associated, a bad frame is dropped. It cannot end the session. */
        if(diff || keys(s,p+99,size-99,group)) return joined?0:-1;
        if(s->fresh) memcpy(s->rsc,p+65,6);
    }
    memcpy(s->replay,p+9,8);
    uint8_t *out=s->response,*r=out+14;
    memset(out,0,sizeof s->response);
    memcpy(out,s->ap,6);memcpy(out+6,s->sta,6);put(out+12,0x888e);
    r[0]=p[0];r[1]=3;r[4]=2;
    put(r+5,first?0x10a:group?0x302:0x30a);
    memcpy(r+9,s->replay,8);
    unsigned len=99;
    if(first) {
        memcpy(r+17,s->snonce,32);
        memcpy(r+99,q9_wpa_rsn,22);put(r+97,22);len+=22;
    }
    put(r+2,len-4);
    if(mac(s->ptk,16,r,len,r+81,16)) return -1;
    s->phase=first?WPA_WAIT_M3:WPA_COMPLETE;
    return 14+len;
}
