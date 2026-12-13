/* Portable OS-9 common header integrity; all access is byte-oriented. */
#ifndef Q9A_MODULE_FORMAT_H
#define Q9A_MODULE_FORMAT_H
#include <stdint.h>
#include <stddef.h>
#include "module_bytes.h"
#include "crc24.h"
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
/* The revision field follows the two-byte CPU sync word on every port. */
static inline int q9_module_revision_valid(const uint8_t *m, size_t size)
{
    return size >= 4 && q9a_read16(m + 2) == Q9A_MODULE_REVISION;
}

static inline uint16_t q9_module_parity(const uint8_t *header)
{
    uint16_t parity = 0;
    for (unsigned i = 0; i < Q9A_MODULE_HEADER; i += 2)
        parity ^= q9a_read16(header + i);
    return parity;
}

static inline int q9_module_crc_valid(const uint8_t *m, size_t size)
{
    return size >= 4 && !m[size - 4] &&
           q9_crc24_update(m, size, Q9_CRC24_START) == Q9A_CRC_RESIDUE;
}

/* Generic integrity only. Alignment and relocation belong to the target. */
static inline int q9_module_integrity(const uint8_t *m, size_t size, uint16_t sync)
{
    if (size < Q9A_MODULE_HEADER + 4 ||
        m[0] != (sync & 0xffU) || m[1] != (sync >> 8) ||
        !q9_module_revision_valid(m, size) ||
        !q9_module_crc_valid(m, size)) return 0;
    uint32_t declared = q9a_read32(m+4);
    uint32_t name = q9a_read32(m+12);
    if (declared != size || name < Q9A_MODULE_HEADER || name >= size - 4) return 0;
    size_t end = name;
    while (end < size - 4 && m[end]) end++;
    if (end == size - 4) return 0;
    return q9_module_parity(m) == 0xffff;
}

static inline int q9a_module_integrity(const uint8_t *m, size_t size)
{
    return !(size % 4) && q9_module_integrity(m, size, Q9A_MODULE_SYNC);
}
#endif
