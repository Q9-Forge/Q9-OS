/* Kernel-side validation and placement of a raw boot module stream. */
#ifndef Q9_BOOT_BUNDLE_H
#define Q9_BOOT_BUNDLE_H
#include "boot_info.h"
#include "../core/module_format.h"
#include "abi.h"
#include "../../include/q9boot_slots.h"
#define Q9_BOOT_MAX_MODULES 128

/* Check the staging image without allocating the kernel's placement pool.
 * Older relocation profiles leave the stream length word zero. */
static inline int q9_native_boot_valid(const uint8_t *p, size_t length)
{
    unsigned count=0;
    size_t placed=4096; /* first page holds the directory */
    if(length>Q9A_BOOT_FILE_LIMIT) return 0;
    while(length) {
        unsigned n=q9_boot_module(p,length,Q9A_MODULE_SYNC);
        if(!n || (n&3) || count>=Q9_BOOT_MAX_MODULES) return 0;
        if(!count) {
            if(!q9_boot_kernel(p) || q9a_read32(p+36)!=Q9A_BOOT_ENTRY_OFFSET ||
               q9a_read64(p+0x58)!=UINT64_C(0x315049434b394151)) return 0;
            unsigned expected=q9a_read32(p+0x64);
            if(expected && expected!=length) return 0;
        }
        placed+=(n+4095U)&~4095U;
        if(placed>Q9A_BOOT_FILE_LIMIT) return 0;
        ++count;
        p+=n;
        length-=n;
    }
    return count>=2;
}

typedef int (*q9_boot_read)(void *,void *,size_t);
static inline int q9_boot_bundle(q9_boot_read read,void *context,size_t length,
    uint8_t *pool,size_t capacity,struct q9a_boot_module *modules,
    struct q9a_boot_info *info,const uint8_t **kernel,size_t *kernel_size)
{
    size_t used=0,count=0;
    *kernel=0;*kernel_size=0;
    *info=(struct q9a_boot_info){Q9A_BOOT_MAGIC,0,modules,0};
    while(length) {
        uint8_t header[Q9A_MODULE_HEADER];
        if(count==Q9_BOOT_MAX_MODULES || length<sizeof(header) ||
           read(context,header,sizeof(header))) return -1;
        size_t size=q9a_read32(header+4);
        if(size<sizeof(header)+4 || size%4 || size>length || used>capacity || size>capacity-used) return -1;
        uint8_t *m=pool+used;
        for(size_t i=0;i<sizeof(header);i++) m[i]=header[i];
        if(read(context,m+sizeof(header),size-sizeof(header)) || !q9a_module_integrity(m,size)) return -1;
        if(!count) { *kernel=m;*kernel_size=size; }
        else modules[count-1]=(struct q9a_boot_module){m,m+size,Q9A_ABI_REV};
        used+=(size+4095)&~(size_t)4095;
        length-=size;count++;
    }
    if(count<2) return -1;
    info->count=count-1;
    return 0;
}
#endif
