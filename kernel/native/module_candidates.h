/* Size candidate storage without trusting or validating the file's headers. */
#ifndef Q9A_MODULE_CANDIDATES_H
#define Q9A_MODULE_CANDIDATES_H
#include "q9k_module.h"
#include "../core/module_bytes.h"
#include "q9k_moddir.h"
struct module_candidate { uint32_t source,destination;Q9X_ModuleInfo info;Q9X_ModDirEntry *entry; };
static uint32_t module_candidate_count(const uint8_t *file,uint32_t size)
{
    uint32_t count=0;
    for(uint32_t offset=0;offset<size;) {
        count++;
        uint32_t remaining=size-offset;
        if(remaining<92) break;
        const uint8_t *m=file+offset;
        uint32_t length=q9a_read32(m+4);
        /* Reserve one entry for an invalid tail, then let the normal validator
           report the original error in file order. Never follow an invalid size. */
        if(length<92 || length>remaining) break;
        offset+=length;
    }
    return count;
}
#endif
