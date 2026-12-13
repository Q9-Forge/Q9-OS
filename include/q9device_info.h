#ifndef Q9_DEVICE_INFO_H
#define Q9_DEVICE_INFO_H
#include <stdint.h>
struct q9a_device_info {
    char name[33], driver[32], manager[32];
    uint8_t active, selector, reserved;
    uint32_t paths, references, attachments;
};
_Static_assert(sizeof(struct q9a_device_info)==112, "device report ABI");
#endif
