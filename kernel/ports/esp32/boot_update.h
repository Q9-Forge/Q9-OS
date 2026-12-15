/* Adapter for the two preallocated RBF extents on mapped ESP32 flash.
 * Only this port needs the loader's address map. */
#include "platform.h"
#include "boot_image.h"
#define BANK_LIMIT Q9E_BANK_SIZE

static const uint8_t *bank_data(int fd)
{
    uint8_t descriptor[256];
    if(q9_getstat(fd,Q9A_SS_FD,descriptor)<0)return 0;
    unsigned first=q9e_extent(descriptor);
    return first?(const uint8_t *)(Q9E_VOLUME_BASE+first*512):0;
}
static const uint8_t *running_bank(void)
{
    return (const uint8_t *)(Q9E_VOLUME_BASE+Q9E_HANDOFF->boot_lsn*512);
}

static int compatible_bank(const uint8_t *data,unsigned size)
{
    if(!q9e_validate_boot(data,size))return 0;
    const uint8_t *running=running_bank();
    unsigned left=Q9E_HANDOFF->common.ranges[0].size;
    if(left>BANK_LIMIT)return 0;
    while(size && left) {
        unsigned a=q9a_read32(data+4),b=q9a_read32(running+4);
        if(!a || !b || a>size || b>left || !q9_boot_same_module(data,running))return 0;
        data+=a;size-=a;running+=b;left-=b;
    }
    return !size && !left;
}
