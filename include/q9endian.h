//-------------------------------------------------------------------------------------------------
// File:         q9endian.h
//
// Description:  Inline accessors for little-endian fields in Q9 wire and module formats.
//-------------------------------------------------------------------------------------------------
#ifndef Q9_ENDIAN_H
#define Q9_ENDIAN_H

#include <stdint.h>

static inline uint16_t q9_getle16(const uint8_t *p, uint32_t off)
{ return (uint16_t)(p[off] | ((uint16_t)p[off + 1U] << 8)); }

static inline uint32_t q9_getle32(const uint8_t *p, uint32_t off)
{ return (uint32_t)q9_getle16(p, off) | ((uint32_t)q9_getle16(p, off + 2U) << 16); }

static inline void q9_putle16(uint8_t *p, uint32_t off, uint16_t value)
{
    p[off] = (uint8_t)value;
    p[off + 1U] = (uint8_t)(value >> 8);
}

static inline void q9_putle32(uint8_t *p, uint32_t off, uint32_t value)
{
    q9_putle16(p, off, (uint16_t)value);
    q9_putle16(p, off + 2U, (uint16_t)(value >> 16));
}

#endif
