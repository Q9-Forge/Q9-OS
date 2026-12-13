/* Kernel-side validation and placement of a raw boot module stream. */
#ifndef Q9_BOOT_BUNDLE_H
#define Q9_BOOT_BUNDLE_H
#include "boot_info.h"
#include "../core/module_format.h"
#include "abi.h"
#define Q9_BOOT_MAX_MODULES 128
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
