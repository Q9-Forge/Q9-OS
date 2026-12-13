/* Common native-code checks; callers validate the module header and CRC first. */
#ifndef Q9A_MODULE_NATIVE_H
#define Q9A_MODULE_NATIVE_H
#include <stddef.h>
#include "../core/module_bytes.h"
#include "native_cpu.h"
#include "execution_profile.h"
/* A complete native instruction must be outside the header and final CRC. */
static inline int q9a_module_code_address(const uint8_t *image,size_t size,uintptr_t address)
{
    uintptr_t base=(uintptr_t)image;
    return size>=96 && !(address&3) && address>=base && address-base>=88 && address-base<=size-8;
}
/* Entry/idata offsets have already passed common header bounds validation. */
static inline int q9a_program_profile(const uint8_t *m,uint32_t entry,uint32_t idata)
{
    uint32_t branch = Q9_NATIVE_BRANCH;
    return entry>=88 && !(entry&3) && entry<=idata && idata-entry>=24 &&
        q9a_read32(m+entry)==branch && !q9a_read32(m+entry+4) &&
        q9a_read64(m+entry+8)==Q9A_PROFILE_MAGIC && q9a_read64(m+entry+16)==Q9A_EXECUTION_ABI;
}
#endif
