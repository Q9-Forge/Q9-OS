/* Shared byte-oriented CRC-24 update (polynomial 0x800063).
 * Callers choose the seed, covered bytes, and any final complement/trailer. */
#ifndef Q9_COMMON_CRC24_H
#define Q9_COMMON_CRC24_H

#include <stddef.h>
#include <stdint.h>

#define Q9_CRC24_MASK  0x00FFFFFFU
#define Q9_CRC24_POLY  0x00800063U
#define Q9_CRC24_RESIDUE 0x00800FE3U /* Valid module including its trailer. */
#define Q9_CRC24_START 0x00FFFFFFU

static inline uint32_t q9_crc24_update(const uint8_t *data, size_t size,
                                       uint32_t crc)
{
    crc &= Q9_CRC24_MASK;
    while (size-- != 0U) {
        crc ^= (uint32_t)*data++ << 16;
        for (unsigned int bit = 0U; bit < 8U; ++bit)
            crc = (crc << 1) ^ ((crc & 0x00800000U) ? Q9_CRC24_POLY : 0U);
        crc &= Q9_CRC24_MASK;
    }
    return crc;
}

#endif
