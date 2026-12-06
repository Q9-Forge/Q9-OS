/*-------------------------------------------------------------------------------------------------
 * File:         q9k_endian.h
 *
 * Description:  Explicit big-endian and little-endian reads and writes of 16- and 32-bit values
 *               at any byte address. All access is byte by byte, so neither the alignment nor the
 *               byte order of the running CPU matters. 68k modules are big-endian, x86 and ARM64
 *               modules little-endian.
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_ENDIAN_H
#define Q9K_ENDIAN_H

#include "q9k_base.h"

/* The caller guarantees that the 2 or 4 bytes at p are accessible. */
Q9K_API uint16_t q9k_read_u16_be(const uint8_t *p);
Q9K_API uint16_t q9k_read_u16_le(const uint8_t *p);
Q9K_API uint32_t q9k_read_u32_be(const uint8_t *p);
Q9K_API uint32_t q9k_read_u32_le(const uint8_t *p);
Q9K_API void q9k_write_u16_be(uint8_t *p, uint16_t value);
Q9K_API void q9k_write_u16_le(uint8_t *p, uint16_t value);
Q9K_API void q9k_write_u32_be(uint8_t *p, uint32_t value);
Q9K_API void q9k_write_u32_le(uint8_t *p, uint32_t value);

#ifdef Q9K_HEADER_ONLY
#include "q9k_endian.c"
#endif

#endif /* Q9K_ENDIAN_H */
