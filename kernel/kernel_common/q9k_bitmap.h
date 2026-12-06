/*-------------------------------------------------------------------------------------------------
 * File:         q9k_bitmap.h
 *
 * Description:  Portable Q9-System bitmap allocation primitives (Q$SchBit, Q$AllBit, Q$DelBit).
 *               A set bit (1) marks a resource in use, a clear bit (0) marks it free. Bits are
 *               numbered 0..N-1 in MSB-first order within each byte: bit 0 is 0x80 in byte 0,
 *               bit 7 is 0x01 in byte 0, bit 8 is 0x80 in byte 1.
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

#ifndef Q9K_BITMAP_H
#define Q9K_BITMAP_H

#include "q9k_base.h"

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_bitmap_mask
 * Description:  Returns the single-bit byte mask for a bit index (MSB-first: bit 0 -> 0x80,
 *               bit 7 -> 0x01).
 * Parameter:    uint32_t bit                     zero-based bit number
 * Return:       uint8_t                          single-bit mask inside its byte
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint8_t q9k_bitmap_mask(uint32_t bit);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_bitmap_test
 * Description:  Tests whether a bit is set (in use). Returns Q9K_FALSE if bitmap is NULL or bit
 *               lies outside byte_len * 8.
 * Parameter:    const uint8_t *bitmap            bitmap start pointer
 *               size_t byte_len                  bitmap length in bytes
 *               uint32_t bit                     zero-based bit number
 * Return:       int                              Q9K_TRUE (1) if set, Q9K_FALSE (0) otherwise
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_bitmap_test(const uint8_t *bitmap, size_t byte_len, uint32_t bit);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_bitmap_allocate
 * Description:  Marks up to count bits starting at first_bit as in use (Q$AllBit). Clamps safely
 *               at the end of the bitmap and never wraps bit indices.
 * Parameter:    uint8_t *bitmap                  bitmap start pointer
 *               size_t byte_len                  bitmap length in bytes
 *               uint32_t first_bit               first zero-based bit to mark
 *               uint32_t count                   number of bits to mark
 * Return:       uint32_t                         number of bits actually processed within bounds
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_bitmap_allocate(uint8_t *bitmap, size_t byte_len,
                                     uint32_t first_bit, uint32_t count);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_bitmap_deallocate
 * Description:  Marks up to count bits starting at first_bit as free (Q$DelBit). Clamps safely
 *               at the end of the bitmap and never wraps bit indices.
 * Parameter:    uint8_t *bitmap                  bitmap start pointer
 *               size_t byte_len                  bitmap length in bytes
 *               uint32_t first_bit               first zero-based bit to clear
 *               uint32_t count                   number of bits to clear
 * Return:       uint32_t                         number of bits actually processed within bounds
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_bitmap_deallocate(uint8_t *bitmap, size_t byte_len,
                                       uint32_t first_bit, uint32_t count);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_bitmap_search
 * Description:  Finds the first contiguous free (0-bit) range of length count starting at
 *               first_bit (Q$SchBit, first-fit). If no range of length count exists (or count
 *               is 0), reports the start and length of the largest free block found in out_start
 *               and out_count (0/0 if none) and returns Q9K_FALSE.
 * Parameter:    const uint8_t *bitmap            bitmap start pointer
 *               size_t byte_len                  bitmap length in bytes
 *               uint32_t first_bit               first zero-based bit to inspect
 *               uint32_t count                   required number of contiguous free bits
 *               uint32_t *out_start              receives start bit (may be NULL)
 *               uint32_t *out_count              receives length in bits (may be NULL)
 * Return:       int                              Q9K_TRUE (1) if found, Q9K_FALSE (0) otherwise
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_bitmap_search(const uint8_t *bitmap, size_t byte_len,
                              uint32_t first_bit, uint32_t count,
                              uint32_t *out_start, uint32_t *out_count);

#ifdef Q9K_HEADER_ONLY
#include "q9k_bitmap.c"
#endif

#endif /* Q9K_BITMAP_H */
