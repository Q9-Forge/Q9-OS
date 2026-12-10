/* Portable OS-9 common header integrity; all access is byte-oriented. */
#ifndef Q9A_MODULE_FORMAT_H
#define Q9A_MODULE_FORMAT_H
#include <stdint.h>
#include <stddef.h>
#include "module_bytes.h"
#include "../kernel_common/crc24.h"
#define Q9A_MODULE_HEADER 88U
#define Q9A_MODULE_REVISION 2U
#define Q9A_CRC_RESIDUE 0x800fe3U
#ifndef Q9A_MODULE_SYNC
#ifdef Q9X_MODULE_SYNC
#define Q9A_MODULE_SYNC Q9X_MODULE_SYNC
#else
#define Q9A_MODULE_SYNC 0xff79U
#endif
#endif
static inline int q9a_module_integrity(const uint8_t *m, size_t size)
{
    if (size < Q9A_MODULE_HEADER + 4 || size % 4 ||
        m[0] != (Q9A_MODULE_SYNC & 0xffU) || m[1] != (Q9A_MODULE_SYNC >> 8) ||
        m[2] != Q9A_MODULE_REVISION || m[3] ||
        m[size - 4] || q9_crc24_update(m, size, Q9_CRC24_START) != Q9A_CRC_RESIDUE) return 0;
    uint32_t declared = q9a_read32(m+4);
    uint32_t name = q9a_read32(m+12);
    if (declared != size || name < Q9A_MODULE_HEADER || name >= size - 4) return 0;
    size_t end = name;
    while (end < size - 4 && m[end]) end++;
    if (end == size - 4) return 0;
    uint16_t parity = 0;
    for (unsigned int i = 0; i < Q9A_MODULE_HEADER; i += 2)
        parity ^= q9a_read16(m+i);
    return parity == 0xffff;
}
#endif
