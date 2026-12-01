/* Size candidate storage without trusting or validating the file's headers. */
#ifndef Q9A_MODULE_CANDIDATES_H
#define Q9A_MODULE_CANDIDATES_H
#include "q9x86_module.h"
#include "q9x86_moddir.h"
struct module_candidate { uint32_t source,destination;Q9X_ModuleInfo info;Q9X_ModDirEntry *entry; };
static uint32_t module_candidate_count(const uint8_t *file,uint32_t size)
{
    uint32_t count=0;
    for(uint32_t offset=0;offset<size;) {
        count++;
        uint32_t remaining=size-offset;
        if(remaining<92) break;
        const uint8_t *m=file+offset;
        uint32_t length=(uint32_t)m[4]|(uint32_t)m[5]<<8|(uint32_t)m[6]<<16|(uint32_t)m[7]<<24;
        /* Reserve one entry for an invalid tail, then let the normal validator
           report the original error in file order. Never follow an invalid size. */
        if(length<92 || length>remaining) break;
        offset+=length;
    }
    return count;
}
#endif
