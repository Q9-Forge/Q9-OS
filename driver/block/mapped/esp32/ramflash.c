/* Flash programming requires the ROM/cache gate. */
#include "module_calls.h"
uint32_t flash_commit(uint32_t lba, const uint8_t *in)
{
    uint32_t block[5] = {0x100f2U,0,sizeof(block),lba,(uintptr_t)in};
    return q9e_kcall(block);
}
