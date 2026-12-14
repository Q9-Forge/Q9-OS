/* Read-only validation shared by the IRAM loader and the update adapter.
 * The loader cannot refer to strings or tables in the unmapped kernel. */
#ifndef Q9E_BOOT_IMAGE_H
#define Q9E_BOOT_IMAGE_H
#include "q9boot_slots.h"

static inline uint32_t q9e_be(const volatile uint8_t *p,unsigned n)
{ uint32_t v=0;while(n--)v=(v<<8)|*p++;return v; }

static inline uint32_t q9e_extent(const uint8_t *fd)
{
    unsigned first=q9e_be(fd+16,3),count=q9e_be(fd+19,2);
    if((fd[0]&128) || !first || (first&127) || first>=Q9E_SECTORS ||
       count!=Q9E_BANK_SIZE/512 || count>Q9E_SECTORS-first || q9e_be(fd+24,2))return 0;
    return first;
}

/* Return the platform module offset. Zero means the boot stream is unusable. */
static inline unsigned q9e_validate_boot(const uint8_t *p,unsigned size)
{
    if(size>Q9E_BANK_SIZE)return 0;
    unsigned platform=q9_boot_module(p,size,0x5854);
    if(!platform || !q9_boot_kernel(p) || q9a_read32(p+36)<96)return 0;
    unsigned heap=q9a_read32(p+44),iram=q9a_read32(p+64);
    if(heap>0x2c000 || (heap&15) || iram<0x40084000U || iram>=0x400a0000U || (iram&15))return 0;
    unsigned last=0;
    for(unsigned off=0;off<size;) {
        const uint8_t *m=p+off;
        unsigned n=off?q9_boot_module(m,size-off,0x5854):platform;
        if(!n || (n&3))return 0;
        unsigned address=q9a_read32(m+72);
        if((address || !off) && address!=Q9E_BOOT_BASE+off)return 0;
        const uint8_t *name=m+q9a_read32(m+12);
        if(off==platform && (q9a_read16(m+18)!=0xc01 || !q9a_read32(m+36) ||
           name[0]!='p'||name[1]!='l'||name[2]!='a'||name[3]!='t'||name[4]!='f'||
           name[5]!='o'||name[6]!='r'||name[7]!='m'||name[8]))return 0;
        last=off;
        off+=n;
    }
    const uint8_t *end=p+last;
    const uint8_t *name=end+q9a_read32(end+12);
    if(last<=platform || q9a_read16(end+18)!=0x101 || !q9a_read32(end+36) ||
       name[0]!='s'||name[1]!='y'||name[2]!='s'||name[3]!='g'||name[4]!='o'||name[5])return 0;
    return platform;
}
#endif
