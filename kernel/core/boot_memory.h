/* Q9 loader RAM handoff v1. Byte-encoded, big endian; usable from classic C,
 * 32/64-bit CPUs and either byte order. No pointers or native-width fields.
 * Header: magic:u32, version:u16, record-size:u16, count:u32, byte-size:u32.
 * Record: base:u64, length:u64, capabilities:u32, lifetime:u32.
 * Only ordinary byte-addressable, immediately free blocks enter the arena. */
#ifndef Q9_BOOT_MEMORY_H
#define Q9_BOOT_MEMORY_H
#define Q9_BOOT_MEMORY_MAX 64
#define Q9_BOOT_MEMORY_RECORD 24
#define Q9_BOOT_MEMORY_SIZE (16 + Q9_BOOT_MEMORY_MAX * Q9_BOOT_MEMORY_RECORD)
#define Q9_BOOT_RAM_BYTE 1UL
#define Q9_BOOT_RAM_EXEC 2UL
#define Q9_BOOT_RAM_DMA 4UL
#define Q9_BOOT_RAM_FREE 0UL
#define Q9_BOOT_RAM_RECLAIMABLE 1UL
struct q9_boot_memory { unsigned char bytes[Q9_BOOT_MEMORY_SIZE]; };
#if defined(__GNUC__)
#define Q9_BOOT_FN static __attribute__((unused))
#else
#define Q9_BOOT_FN static
#endif
Q9_BOOT_FN unsigned long q9_boot_u32(const volatile unsigned char *p)
{ return ((unsigned long)p[0]<<24)|((unsigned long)p[1]<<16)|((unsigned long)p[2]<<8)|p[3]; }
Q9_BOOT_FN void q9_boot_put32(volatile unsigned char *p,unsigned long v)
{ p[0]=(unsigned char)(v>>24);p[1]=(unsigned char)(v>>16);p[2]=(unsigned char)(v>>8);p[3]=(unsigned char)v; }
Q9_BOOT_FN void q9_boot_memory_init(struct q9_boot_memory *m)
{
    unsigned int i;for(i=0;i<Q9_BOOT_MEMORY_SIZE;i++)m->bytes[i]=0;
    q9_boot_put32(m->bytes,0x51394d31UL);m->bytes[5]=1;m->bytes[7]=24;
    q9_boot_put32(m->bytes+12,16);
}
Q9_BOOT_FN int q9_boot_memory_add(struct q9_boot_memory *m,unsigned long bhi,unsigned long blo,
    unsigned long lhi,unsigned long llo,unsigned long caps,unsigned long lifetime)
{
    unsigned long n=q9_boot_u32(m->bytes+8);unsigned char *p;
    if(n>=Q9_BOOT_MEMORY_MAX)return 0;
    p=m->bytes+16+n*24;
    q9_boot_put32(p,bhi);q9_boot_put32(p+4,blo);q9_boot_put32(p+8,lhi);q9_boot_put32(p+12,llo);
    q9_boot_put32(p+16,caps);q9_boot_put32(p+20,lifetime);
    q9_boot_put32(m->bytes+8,n+1);q9_boot_put32(m->bytes+12,16+(n+1)*24);return 1;
}
Q9_BOOT_FN int q9_boot_compare8(const unsigned char *a,const unsigned char *b)
{ unsigned int i;for(i=0;i<8;i++)if(a[i]!=b[i])return a[i]<b[i]?-1:1;return 0; }
/* Validate the entire map before modifying an allocator. max is the largest
 * representable exclusive end; blocks must be sorted, disjoint and aligned. */
Q9_BOOT_FN int q9_boot_memory_valid(const struct q9_boot_memory *m,
    unsigned long maxhi,unsigned long maxlo,unsigned long alignment)
{
    unsigned long n,i,caps;unsigned int carry,sum;int j;
    unsigned char previous[8],end[8],limit[8];const unsigned char *p;
    if(!m || !alignment || (alignment&(alignment-1)))return 0;
    if(q9_boot_u32(m->bytes)!=0x51394d31UL || m->bytes[4] || m->bytes[5]!=1 ||
       m->bytes[6] || m->bytes[7]!=24)return 0;
    n=q9_boot_u32(m->bytes+8);
    if(!n || n>Q9_BOOT_MEMORY_MAX || q9_boot_u32(m->bytes+12)!=16+n*24)return 0;
    for(j=0;j<8;j++)previous[j]=0;
    q9_boot_put32(limit,maxhi);q9_boot_put32(limit+4,maxlo);
    for(i=0;i<n;i++) {
        p=m->bytes+16+i*24;caps=q9_boot_u32(p+16);
        if(!caps || (caps&~7UL) || q9_boot_u32(p+20)>1 ||
           (!q9_boot_u32(p+8)&&!q9_boot_u32(p+12)) ||
           (q9_boot_u32(p+4)&(alignment-1)) || (q9_boot_u32(p+12)&(alignment-1)) ||
           q9_boot_compare8(p,previous)<0)return 0;
        carry=0;
        for(j=7;j>=0;j--) {sum=p[j]+p[j+8]+carry;end[j]=(unsigned char)sum;carry=sum>>8;}
        if(carry || q9_boot_compare8(end,limit)>0)return 0;
        for(j=0;j<8;j++)previous[j]=end[j];
    }
    return 1;
}
#endif
