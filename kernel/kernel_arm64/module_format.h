/* Portable Q9-System common header integrity; all access is byte-oriented. */
#ifndef Q9A_MODULE_FORMAT_H
#define Q9A_MODULE_FORMAT_H
#include <stdint.h>
#include <stddef.h>
#include "module_bytes.h"
#if !defined(Q9K_BASE_H) && !defined(Q9K_HEADER_ONLY)
#define Q9K_HEADER_ONLY
#endif
#include "../kernel_common/q9k_modcheck.h"
#define Q9A_MODULE_HEADER 88U
#define Q9A_MODULE_REVISION 2U
#define Q9A_CRC_RESIDUE Q9K_CRC24_RESIDUE
static inline uint32_t q9a_crc24(const uint8_t *data, size_t size)
{
    return q9k_crc24_update(Q9K_CRC24_START, data, size);
}
static inline int q9a_module_integrity(const uint8_t *m, size_t size)
{
    if (size < Q9A_MODULE_HEADER + 4 || size % 4 ||
        m[0] != 0x79 || m[1] != 0xff || m[2] != Q9A_MODULE_REVISION || m[3] ||
        !q9k_crc24_check_word(m, size)) return 0;
    uint32_t declared = q9a_read32(m+4);
    uint32_t name = q9a_read32(m+12);
    if (declared != size || name < Q9A_MODULE_HEADER || name >= size - 4) return 0;
    size_t end = name;
    while (end < size - 4 && m[end]) end++;
    if (end == size - 4) return 0;
    return q9k_header_parity_ok_le16(m, Q9A_MODULE_HEADER);
}
#endif
