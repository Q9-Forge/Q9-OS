#pragma once
#include "install_file.h"

/* Only these leaf names are ever interpreted as destinations. A bootfile
 * replacement must also match the installed layout. */
#define Q9_NET_COMPONENTS(X) \
    X("/dd/MODULES","netip",0xc01) \
    X("/dd/MODULES","sockman",0xd01) \
    X("/dd/MODULES","sock",0xf00) \
    X("/dd/CMDS","ifconfig",0x101) \
    X("/dd/CMDS","netstat",0x101) \
    X("/dd/CMDS","tcpecho",0x101)
struct destination {
    const char *dir,*leaf,*path,*stage,*backup;
    unsigned type;
};
#define TARGET(d,n,t) {d,n,d "/" n,d "/" n ".new",d "/" n ".old",t},
static const struct destination targets[]={
    Q9_NET_COMPONENTS(TARGET)
    TARGET("/dd/CMDS","q9ssh",0x101)
    TARGET("/dd/CMDS","ping",0x101)
    TARGET("/dd/CMDS","netget",0x101)
    TARGET("/dd/CMDS","netcheck",0x101)
    TARGET("/dd/MODULES","bcmrng",0xe01)
    TARGET("/dd/MODULES","rng",0xf00)
    TARGET("/dd/MODULES","wifipi",0xe01)
    TARGET("/dd","q9boot",0)
};
#undef TARGET
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
static uint8_t verify_buffer[Q9_BOOT_LIMIT];
static int read_installed(const char *path)
{
    int fd=q9_open(path,Q9_READ);
    if(fd<0) return fd;
    uint32_t size=0,done=0;
    int ok=!q9_getstat(fd,Q9A_SS_SIZE,&size) && size && size<=sizeof verify_buffer;
    while(ok && done<size) {
        unsigned n=size-done;
        if(n>16384) n=16384;
        ok=q9_read(fd,verify_buffer+done,n)==(int)n;
        done+=n;
    }
    return q9_close(fd) || !ok ? -Q9_ERR_NOTRDY : (int)size;
}
static int named(const uint8_t *b,unsigned n,const char *name,unsigned kind)
{
    unsigned pos=q9a_read32(b+12),len=q9_strlen(name)+1;
    return pos<n && len<=n-pos && q9a_read16(b+18)==kind && equal(b+pos,name,len);
}
static int layout(const uint8_t *a,unsigned n,const uint8_t *b,unsigned m,int migrate)
{
    unsigned index=0;
    while(n && m) {
        unsigned x=q9_boot_module(a,n,Q9X_MODULE_SYNC);
        unsigned y=q9_boot_module(b,m,Q9X_MODULE_SYNC);
        if(!x || !y || ((x|y)&3) || (!index && !q9_boot_kernel(a))) return 0;
        if(!q9_boot_same_module(a,b)) {
            /* Only trusted RAM setup can insert the exact PTY group
             * between scf and sczero on a pre-PKMAN card. */
            if(!migrate || !named(b,y,"sczero",0xe01)) return 0;
#define SKIP(name,type) do { \
    unsigned z=q9_boot_module(a,n,Q9X_MODULE_SYNC); \
    if(!z || (z&3) || !named(a,z,name,type)) return 0; \
    a+=z;n-=z; \
} while(0)
            SKIP("pkman",0xd01);SKIP("pkdvr",0xe01);
            SKIP("pty0",0xf00);SKIP("tty0",0xf00);
            SKIP("pty1",0xf00);SKIP("tty1",0xf00);
#undef SKIP
            migrate=0;
            continue;
        }
        a+=x;n-=x;b+=y;m-=y;index++;
    }
    return index && !n && !m;
}
static int publish_verified(const struct destination *d,const uint8_t *src,unsigned n,int old)
{
    if(!n || n>sizeof verify_buffer) return Q9_ERR_PARAM;
    if(old==(int)n && equal(src,verify_buffer,n)) return 0;
    int dir=q9_open(d->dir,Q9_READ|Q9_DIR);
    if(dir<0) return -dir;
    unsigned off=q9_strlen(d->dir)+1;
    /* The RAM boot group spans modules, so stage from owned storage. */
    memcpy(verify_buffer,src,n);
    int rc=stage_file(d->stage,verify_buffer,n);
    if(!rc) {
        if(read_installed(d->stage)!=(int)n || !equal(src,verify_buffer,n)) {
            remove_file(d->stage);rc=Q9_ERR_BMCRC;
        } else if(old<0 ? move(dir,d->stage+off,d->leaf) :
                  q9_publish_staged(dir,1,d->leaf,d->stage+off,d->backup+off,
                                    d->path,d->backup,remove_file,move)) {
            rc=Q9_ERR_NOTRDY;
        } else if(read_installed(d->path)!=(int)n || !equal(src,verify_buffer,n)) {
            if(!move(dir,d->leaf,d->stage+off) && old>0) move(dir,d->backup+off,d->leaf);
            rc=Q9_ERR_BMCRC;
        }
    }
    int closed=q9_close(dir);
    return rc?rc:-closed;
}
static int install_target(const struct destination *d,const uint8_t *src,unsigned n,int setup)
{
    if(!n || n>sizeof verify_buffer || (n&3)) return Q9_ERR_BMID;
    int old=read_installed(d->path);
    if(old<0 && (old!=-Q9_ERR_PNNF || !setup)) return -old;
    if(d->type) {
        if(q9_boot_module(src,n,Q9X_MODULE_SYNC)!=n || !named(src,n,d->leaf,d->type) ||
           (old>0 && (q9_boot_module(verify_buffer,old,Q9X_MODULE_SYNC)!=(unsigned)old ||
                      !q9_boot_same_module(src,verify_buffer)))) return Q9_ERR_BMID;
    } else if(old<=0 || !layout(src,n,verify_buffer,old,setup)) return Q9_ERR_BMID;
    return publish_verified(d,src,n,old);
}
