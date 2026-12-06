/* Unaligned little-endian field readers shared by native module consumers. */
#ifndef Q9A_MODULE_BYTES_H
#define Q9A_MODULE_BYTES_H
#include <stdint.h>
#if !defined(Q9K_BASE_H) && !defined(Q9K_HEADER_ONLY)
#define Q9K_HEADER_ONLY
#endif
#include "../kernel_common/q9k_endian.h"
static inline uint16_t q9a_read16(const uint8_t *p)
{ return q9k_read_u16_le(p); }
static inline uint32_t q9a_read32(const uint8_t *p)
{ return q9k_read_u32_le(p); }
static inline uint64_t q9a_read64(const uint8_t *p)
{ return (uint64_t)q9a_read32(p)|(uint64_t)q9a_read32(p+4)<<32; }
#endif
