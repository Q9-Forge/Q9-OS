#pragma once
#include "publish_file.h"

/* The PC loader accepts byte-packed streams. ARM requires word alignment. */
#ifndef Q9_MODULE_ALIGNMENT
#define Q9_MODULE_ALIGNMENT 4U
#endif

/* Only these leaf names are ever interpreted as destinations. A bootfile
 * replacement must also match the installed layout. */
#define Q9_NET_COMPONENTS(X) \
    X("/dd/MODULES","netip",0xc01) \
    X("/dd/MODULES","sockman",0xd01) \
    X("/dd/MODULES","sock",0xf00) \
    X("/dd/CMDS","ifconfig",0x101) \
    X("/dd/CMDS","netstat",0x101) \
    X("/dd/CMDS","tcpecho",0x101) \
    X("/dd/CMDS","ping",0x101) \
    X("/dd/CMDS","netcheck",0x101) \
    X("/dd/CMDS","wget",0x101)
#define TARGET(d,n,t) {d,n,d "/" n,d "/" n ".new",d "/" n ".old",t},
static const struct destination targets[]={
#ifdef Q9_NATIVE_SSH
    /* ARM64 packages its native netip manager as a 0xd01 file manager. */
    TARGET("/dd/MODULES","netip",0xd01)
    TARGET("/dd/CMDS","ping",0x101)
    TARGET("/dd/CMDS","dnslookup",0x101)
    TARGET("/dd/CMDS","tcpcheck",0x101)
    TARGET("/dd/CMDS","netstat",0x101)
    TARGET("/dd/CMDS","wifijoin",0x101)
    TARGET("/dd/CMDS","q9ssh",0x101)
#else
    Q9_NET_COMPONENTS(TARGET)
    TARGET("/dd/CMDS","sntp",0x101)
    TARGET("/dd/CMDS","q9ssh",0x101)
    TARGET("/dd/CMDS","netget",0x101)
#ifdef Q9_RNG_DRIVER
    TARGET("/dd/MODULES",Q9_RNG_DRIVER,0xe01)
#else
    TARGET("/dd/MODULES","bcmrng",0xe01)
#endif
    TARGET("/dd/MODULES","rng",0xf00)
    TARGET("/dd/MODULES","wifipi",0xe01)
#endif
    TARGET(Q9_BOOT_VOLUME,Q9_BOOT_PRIMARY,0)
};
#undef TARGET
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
static int named(const uint8_t *b,unsigned n,const char *name,unsigned kind)
{
    unsigned pos=q9a_read32(b+12),len=q9_strlen(name)+1;
    return pos<n && len<=n-pos && q9a_read16(b+18)==kind && equal(b+pos,name,len);
}
static int layout(const uint8_t *a,unsigned n,const uint8_t *b,unsigned m,int migrate)
{
    unsigned index=0;
    while(n && m) {
        unsigned x=q9_boot_module(a,n,Q9A_MODULE_SYNC);
        unsigned y=q9_boot_module(b,m,Q9A_MODULE_SYNC);
        if(!x || !y || (x%Q9_MODULE_ALIGNMENT || y%Q9_MODULE_ALIGNMENT) || (!index && !q9_boot_kernel(a))) return 0;
        if(!q9_boot_same_module(a,b)) {
            /* Only trusted RAM setup can insert the exact PTY group
             * between scf and sczero on a pre-PKMAN card. */
            if(!migrate || !named(b,y,"sczero",0xe01)) return 0;
#define SKIP(name,type) do { \
    unsigned z=q9_boot_module(a,n,Q9A_MODULE_SYNC); \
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
static int install_target(const struct destination *d,const uint8_t *src,unsigned n,int setup)
{
    if(!n || n>sizeof verify_buffer || (n%Q9_MODULE_ALIGNMENT)) return Q9_ERR_BMID;
    int old=read_installed(d->path);
    if(old<0 && (old!=-Q9_ERR_PNNF || !setup)) return -old;
    if(d->type) {
        if(q9_boot_module(src,n,Q9A_MODULE_SYNC)!=n || !named(src,n,d->leaf,d->type) ||
           (old>0 && (q9_boot_module(verify_buffer,old,Q9A_MODULE_SYNC)!=(unsigned)old ||
                      !q9_boot_same_module(src,verify_buffer)))) return Q9_ERR_BMID;
    } else if(old<=0 || !layout(src,n,verify_buffer,old,setup)) return Q9_ERR_BMID;
    return publish_verified(d,src,n,old);
}
