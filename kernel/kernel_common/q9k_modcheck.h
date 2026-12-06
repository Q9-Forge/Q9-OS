/*-------------------------------------------------------------------------------------------------
 * File:         q9k_modcheck.h
 *
 * Description:  Integrity checks of Q9-System modules shared by all kernels: the 24-bit module
 *               CRC and the 16-bit header parity.
 *
 *               CRC: polynomial $800063, start value $FFFFFF, most significant bit first. A
 *               module stores the complemented CRC of everything before it in its last three
 *               bytes; the CRC over the whole module then leaves the fixed residue $800FE3.
 *               68k modules end in exactly these three bytes. x86 and ARM64 modules end in a
 *               four-byte check sequence: one zero byte, then the three CRC bytes (the "word"
 *               variants below).
 *
 *               Header parity: the last 16-bit word of the module header is the complement of
 *               the XOR of all header words before it, so the XOR over all header words is
 *               $FFFF. The words are big-endian on 68k ($30-byte header) and little-endian on
 *               x86 and ARM64 ($58-byte header).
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

#ifndef Q9K_MODCHECK_H
#define Q9K_MODCHECK_H

#include "q9k_base.h"

#define Q9K_CRC24_POLY        0x00800063U  /* generator polynomial */
#define Q9K_CRC24_START       0x00FFFFFFU  /* start value of a module CRC */
#define Q9K_CRC24_RESIDUE     0x00800FE3U  /* CRC over a whole valid module */
#define Q9K_CRC24_MASK        0x00FFFFFFU  /* the 24 CRC bits */
#define Q9K_CRC24_BYTES       3U           /* stored CRC bytes at the module end */
#define Q9K_CRC24_WORD_BYTES  4U           /* zero byte plus CRC bytes (x86, ARM64) */
#define Q9K_PARITY_OK         0xFFFFU      /* XOR over all words of a valid header */

/* CRC accumulation; count bytes at data must be readable (data is not checked, so that a
 * kernel may checksum memory at address 0). Only the low 24 bits of crc are used. */
Q9K_API uint32_t q9k_crc24_update(uint32_t crc, const uint8_t *data, size_t count);

/* Whole-module CRC check and sealing; Q9K_TRUE / Q9K_FALSE. */
Q9K_API int q9k_crc24_check(const uint8_t *module, size_t size);
Q9K_API int q9k_crc24_check_word(const uint8_t *module, size_t size);
Q9K_API int q9k_crc24_store(uint8_t *module, size_t size);
Q9K_API int q9k_crc24_store_word(uint8_t *module, size_t size);

/* Header parity over length bytes (even, at least one word); Q9K_TRUE / Q9K_FALSE. */
Q9K_API int q9k_header_parity_ok_be16(const uint8_t *header, size_t length);
Q9K_API int q9k_header_parity_ok_le16(const uint8_t *header, size_t length);
Q9K_API int q9k_header_parity_set_be16(uint8_t *header, size_t length);
Q9K_API int q9k_header_parity_set_le16(uint8_t *header, size_t length);

#ifdef Q9K_HEADER_ONLY
#include "q9k_modcheck.c"
#endif

#endif /* Q9K_MODCHECK_H */
