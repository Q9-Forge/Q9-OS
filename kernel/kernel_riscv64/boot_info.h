#ifndef Q9R_BOOT_INFO_H
#define Q9R_BOOT_INFO_H
#include <stdint.h>
#include "../kernel_common/boot_memory.h"

#define Q9R_BOOT_MAGIC UINT64_C(0x513952565f424f31)
struct q9r_boot_info {
    uint64_t magic;
    const void *firmware_tree;
    struct q9_boot_memory memory;
};

const struct q9r_boot_info *q9r_boot_handoff(void);
#endif
