/* Unaligned little-endian field readers shared by native module consumers. */
#ifndef Q9A_MODULE_BYTES_H
#define Q9A_MODULE_BYTES_H
#include <stdint.h>
static inline uint16_t q9a_read16(const uint8_t *p)
{ return (uint16_t)(p[0]|(uint16_t)p[1]<<8); }
static inline uint32_t q9a_read32(const uint8_t *p)
{ return (uint32_t)q9a_read16(p)|(uint32_t)q9a_read16(p+2)<<16; }
static inline uint64_t q9a_read64(const uint8_t *p)
{ return (uint64_t)q9a_read32(p)|(uint64_t)q9a_read32(p+4)<<32; }
#endif
