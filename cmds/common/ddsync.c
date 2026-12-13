/* File receiver on an explicitly started, trusted serial session. */
#include "q9rt.h"
#include "q9endian.h"
#define LIMIT (2U<<20)
#define FRAME 4096U
struct workspace {
    uint8_t packed[LIMIT], data[LIMIT], buf[FRAME+4];
};
static uint32_t crc(const uint8_t *p,unsigned n)
{
    unsigned v=~0U;
    while(n--) {
        v^=*p++;
        for(unsigned i=0;i<8;i++) v=(v>>1)^((v&1)?0xedb88320U:0);
    }
    return ~v;
}
static int receive(uint8_t *p,unsigned n)
{
    unsigned idle=0,got=0;
    while(got<n) {
        unsigned avail=0;
        if(q9_getstat(0,1,&avail)<0 || !avail) {
            if(++idle>300) return -1;
            q9_sleep(2); /* One tick only yields in user state. */
            continue;
        }
        int k=q9_read(0,p+got,n-got);
        if(k<=0) return -1;
        got+=k;
        idle=0;
    }
    return 0;
}
static int packet(uint8_t *p,unsigned n,const char *request)
{
    for(int attempt=0;attempt<5;attempt++) {
        q9_puts(1,attempt?"R":request);
        if(!receive(p,n+4) && crc(p,n)==q9_getle32(p,n)) return 0;
    }
    return -1;
}
static int file_matches(const char *name,uint8_t *data,unsigned size,unsigned sum)
{
    int fd=q9_open(name,Q9_READ);
    if(fd<0) return 0;
    unsigned len=0,got=0;
    if(!q9_getstat(fd,2,&len) && len==size) {
        while(got<size) {
            unsigned n=size-got;
            int r=q9_read(fd,data+got,n>FRAME?FRAME:n);
            if(r<=0) break;
            got+=r;
        }
    }
    q9_close(fd);
    return len==size && got==size && crc(data,size)==sum;
}
/* One length-delimited LZ4 block, decoded only into the fixed workspace. */
static int expand(struct workspace *w,unsigned n,unsigned size)
{
    unsigned in=0,out=0;
    while(in<n) {
        unsigned tag=w->packed[in++],len=tag>>4;
        if(len==15) {
            unsigned x;
            do { if(in==n) return -1; x=w->packed[in++];len+=x; } while(x==255);
        }
        if(len>n-in || len>size-out) return -1;
        memcpy(w->data+out,w->packed+in,len);
        out+=len;in+=len;
        if(in==n) break;
        if(n-in<2) return -1;
        unsigned back=q9_getle16(w->packed,in);
        in+=2;
        if(!back || back>out) return -1;
        len=tag&15;
        if(len==15) {
            unsigned x;
            do { if(in==n) return -1; x=w->packed[in++];len+=x; } while(x==255);
        }
        len+=4;
        if(len>size-out) return -1;
        while(len--) { w->data[out]=w->data[out-back];out++; }
    }
    return out==size?0:-1;
}
static int sync_file(struct workspace *w)
{
    uint8_t *b=w->buf;
    unsigned size=q9_getle32(b,0),sum=q9_getle32(b,4),packed=q9_getle32(b,8);
    if(size>LIMIT || packed>size || !size || !packed || b[107]) return -1;
    char name[100]="/q9/";
    unsigned i=4;
    for(unsigned j=12;b[j];j++) {
        unsigned c=b[j];
        if(c=='/') {
            if(name[i-1]=='/' || name[i-1]=='.') return -1;
            name[i]=0;
            int dir=q9_open(name,0x81);
            if(dir>=0) q9_close(dir);
            else if(q9_makdir(name,3,0x3f)<0) return -1;
        } else if(!((c>='a'&&c<='z') || (c>='A'&&c<='Z') ||
                    (c>='0'&&c<='9') || c=='_' || c=='-' || (c=='.' && name[i-1]!='/'))) return -1;
        name[i++]=(char)c;
    }
    if(name[i-1]=='/' || name[i-1]=='.') return -1;
    name[i]=0;
    if(file_matches(name,w->data,size,sum)) return 0;
    /* Reuse byte-identical files already delivered in the recovery image. */
    char local[101]="/ram/";
    memcpy(local+5,name+4,i-3);
    if(!file_matches(local,w->data,size,sum)) {
        for(unsigned at=0;at<packed;) {
            unsigned n=packed-at;
            if(n>FRAME) n=FRAME;
            if(packet(b,n,"B")) return -1;
            memcpy(w->packed+at,b,n);
            at+=n;
        }
        if(size==packed) memcpy(w->data,w->packed,size);
        else if(expand(w,packed,size)) return -1;
        if(crc(w->data,size)!=sum) return -1;
    }
    int fd=q9_create(name,Q9_WRITE,0x3f);
    if(fd<0) return -1;
    unsigned at=0;
    while(at<size) {
        unsigned n=size-at;
        if(n>FRAME) n=FRAME;
        int sent=q9_write(fd,w->data+at,n);
        if(sent<=0) break;
        at+=sent;
    }
    if(q9_close(fd)<0 || at!=size || !file_matches(name,w->data,size,sum)) return -1;
    return 1;
}
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    struct workspace *w=state;
    if(!fp || fp->owner || fp->mem_size<sizeof(*w)) return 203;
    q9_puts(1,"Q9SYNC1");
    while(!packet(w->buf,108,"H")) {
        if(!q9_getle32(w->buf,0)) {q9_puts(1,"K");return 0;}
        int result=sync_file(w);
        if(result<0) break;
        q9_puts(1,result?"W":"S");
    }
    q9_puts(1,"E");
    return 244;
}
