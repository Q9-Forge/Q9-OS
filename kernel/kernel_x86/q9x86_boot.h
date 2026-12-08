#ifndef Q9X_BOOT_H
#define Q9X_BOOT_H
#include <stdint.h>
#include "../kernel_common/boot_memory.h"
#define Q9X_LOADER_MAGIC 0x51394231U
#define Q9X_LOADER_RANGES 64U
struct q9x_boot_range {uint32_t base,size;};
struct q9x_boot_handoff {
    struct q9_boot_memory memory;
    uint32_t range_count;
    struct q9x_boot_range ranges[Q9X_LOADER_RANGES];
};
struct q9x_boot_handoff *Q9X_LoaderPrepare(uint32_t,uint32_t);
#endif
