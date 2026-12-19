/* Legacy BIOS SMBIOS 2.x entry point and Type 17 memory devices.
 * Inventory only. Never add firmware-reported capacity to the allocator. */
#pragma once
#include <stdint.h>

static uint32_t sm_word(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1]<<8;
}
static uint32_t sm_long(const uint8_t *p)
{
    return sm_word(p) | sm_word(p+2)<<16;
}
static int sm_valid(const uint8_t *p,unsigned n)
{
    uint8_t sum=0;
    while(n--) sum+=*p++;
    return sum==0;
}

static uint32_t sm_memory(const uint8_t *p,unsigned len,unsigned count)
{
    uint64_t kib=0;
    while(count--) {
        if(len<4 || p[1]<4 || p[1]>len) return 0;
        if(p[0]==127) break;
        if(p[0]==17) {
            if(p[1]<14) return 0;
            unsigned size=sm_word(p+12);
            if(size==0xffff) return 0;
            if(size==0x7fff) {
                if(p[1]<32) return 0;
                kib+=(uint64_t)(sm_long(p+28)&0x7fffffffU)<<10;
            } else if(size&0x8000) kib+=size&0x7fff;
            else kib+=size<<10;
        }
        unsigned n=p[1];
        while(n+1<len && (p[n] || p[n+1])) ++n;
        if(n+1>=len) return 0;
        p+=n+2;
        len-=n+2;
    }
    return (kib>>10)<=UINT32_MAX ? (uint32_t)(kib>>10) : 0;
}

static inline uint32_t pc_installed_mib(void)
{
    for(uintptr_t a=0xf0000;a<=0xfffe0;a+=16) {
        const uint8_t *p=(const uint8_t *)a;
        if(sm_long(p)!=0x5f4d535fU || p[5]<31 || p[5]>0x100000-a ||
           !sm_valid(p,p[5]) || sm_long(p+16)!=0x494d445fU ||
           p[20]!='_' || !sm_valid(p+16,15)) continue;
        unsigned len=sm_word(p+22);
        uintptr_t base=sm_long(p+24);
        if(base<0x1000 || base>UINT32_MAX-len) continue;
        return sm_memory((const uint8_t *)base,len,sm_word(p+28));
    }
    return 0;
}
