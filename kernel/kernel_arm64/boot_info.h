/* EL1 loader-to-kernel handoff; all pointers are 64-bit physical addresses. */
#ifndef Q9A_BOOT_INFO_H
#define Q9A_BOOT_INFO_H
#include <stdint.h>
#define Q9A_BOOT_MAGIC UINT64_C(0x5141424f4f543031)
struct q9a_boot_module { const uint8_t *start, *end; uint64_t abi; };
struct q9a_boot_info {
    uint64_t magic, count;
    const struct q9a_boot_module *modules;
};
#endif
