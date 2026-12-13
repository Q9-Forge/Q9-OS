/* EL1 loader-to-kernel handoff; all pointers are 64-bit physical addresses. */
#ifndef Q9A_BOOT_INFO_H
#define Q9A_BOOT_INFO_H
#include <stdint.h>
#include "boot_environment.h"
#define Q9A_BOOT_MAGIC UINT64_C(0x5141424f4f543031)
/* Raw bootfile handoff: count is byte length; modules is the uninterpreted
 * buffer. The kernel converts it to the ordinary module handoff after checking
 * the stream. The SD bootstrap also checks integrity before selecting a slot. */
#define Q9A_BOOT_FILE_MAGIC UINT64_C(0x51414246494c4531)
#define Q9A_BOOT_FILE_LIMIT 0x00100000U
#define Q9A_BOOT_ENTRY_OFFSET 0x800U
struct q9a_boot_module { const uint8_t *start, *end; uint64_t abi; };
struct q9a_boot_info {
    uint64_t magic, count;
    const struct q9a_boot_module *modules;
    void (*early_put)(unsigned char);
};
#endif
