#ifndef Q9A_DRIVER_PROFILE_H
#define Q9A_DRIVER_PROFILE_H
#include "../process_data.h"
#include "../../../../include/q9driver.h"
static inline int q9a_driver_profile(const uint8_t *m,const Q9X_ModuleInfo *info)
{
    uint32_t e=info->exec_offset,i=info->idata_offset;
    return (info->type==Q9X_MT_DRIVER || info->type==Q9X_MT_FILEMAN) && info->language==1 &&
        (info->attributes&Q9X_MA_SUPSTAT) && !info->stack_size &&
        e>=88 && !(e&3) && e<=i && i-e>=24 &&
        q9a_read32(m+e)==Q9_NATIVE_BRANCH && !q9a_read32(m+e+4) &&
        q9a_read64(m+e+8)==Q9A_DRIVER_MAGIC && q9a_read64(m+e+16)==Q9A_DRIVER_ABI &&
        q9a_data_valid(m,info);
}
#endif
