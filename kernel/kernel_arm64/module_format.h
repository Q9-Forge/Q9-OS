/* Portable OS-9 common header integrity; all access is byte-oriented. */
#ifndef Q9A_MODULE_FORMAT_H
#define Q9A_MODULE_FORMAT_H
#include <stdint.h>
#include <stddef.h>
#define Q9A_MODULE_HEADER 88U
#define Q9A_MODULE_REVISION 2U
#define Q9A_CRC_RESIDUE 0x800fe3U
static inline uint32_t q9a_crc24(const uint8_t *data, size_t size)
{
    uint32_t crc = 0xffffffU;
    while (size--) {
        crc ^= (uint32_t)*data++ << 16;
        for (unsigned int bit = 0; bit < 8; bit++)
            crc = ((crc << 1) ^ ((crc & 0x800000U) ? 0x800063U : 0)) & 0xffffffU;
    }
    return crc;
}
static inline int q9a_module_integrity(const uint8_t *m, size_t size)
{
    if (size < Q9A_MODULE_HEADER + 4 || size % 4 ||
        m[0] != 0x79 || m[1] != 0xff || m[2] != Q9A_MODULE_REVISION || m[3] ||
        m[size - 4] || q9a_crc24(m, size) != Q9A_CRC_RESIDUE) return 0;
    uint32_t declared = (uint32_t)m[4] | (uint32_t)m[5] << 8 | (uint32_t)m[6] << 16 | (uint32_t)m[7] << 24;
    uint32_t name = (uint32_t)m[12] | (uint32_t)m[13] << 8 | (uint32_t)m[14] << 16 | (uint32_t)m[15] << 24;
    if (declared != size || name < Q9A_MODULE_HEADER || name >= size - 4) return 0;
    size_t end = name;
    while (end < size - 4 && m[end]) end++;
    if (end == size - 4) return 0;
    uint16_t parity = 0;
    for (unsigned int i = 0; i < Q9A_MODULE_HEADER; i += 2)
        parity ^= (uint16_t)(m[i] | (uint16_t)m[i + 1] << 8);
    return parity == 0xffff;
}
#endif
