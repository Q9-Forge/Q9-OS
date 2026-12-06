/*-------------------------------------------------------------------------------------------------
 * File:         q9k_bitmap.c
 *
 * Description:  Implementation of the Q9-System bitmap allocation primitives (Q$SchBit,
 *               Q$AllBit, Q$DelBit). Plain C89/C11, byte-wise access, MSB-first bit order.
 * Owner:        afoe / gud
 * Version:      0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 * 26-12-06| 0.11| Replace UL integer suffixes with uint32_t / U constants                  | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_HEADER_ONLY
#include "q9k_bitmap.h"
#endif

/* Maximum number of whole bytes whose bit count fits in uint32_t without overflow. */
#define Q9K_BITMAP_MAX_BITS  ((uint32_t)0xFFFFFFFFU)
#define Q9K_BITMAP_MAX_BYTES ((size_t)(Q9K_BITMAP_MAX_BITS / 8U))

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_bitmap_total_bits
 * Description:  Converts a bitmap byte length to its bit count, clamping at UINT32_MAX to avoid
 *               overflow on both 32-bit and 64-bit platforms.
 * Parameter:    size_t byte_len                  bitmap length in bytes
 * Return:       uint32_t                         number of addressable bits
 *-------------------------------------------------------------------------------------------------*/
Q9K_PRIVATE uint32_t q9k_bitmap_total_bits(size_t byte_len)
{
    if (byte_len > Q9K_BITMAP_MAX_BYTES) {
        return Q9K_BITMAP_MAX_BITS;
    }
    return (uint32_t)(byte_len * 8U);
}

Q9K_API uint8_t q9k_bitmap_mask(uint32_t bit)
{
    return (uint8_t)(0x80U >> (bit & 7U));
}

Q9K_API int q9k_bitmap_test(const uint8_t *bitmap, size_t byte_len, uint32_t bit)
{
    size_t index;

    if (bitmap == NULL || byte_len == 0U) {
        return Q9K_FALSE;
    }
    index = (size_t)(bit >> 3);
    if (index >= byte_len) {
        return Q9K_FALSE;
    }
    return ((bitmap[index] & q9k_bitmap_mask(bit)) != 0U) ? Q9K_TRUE : Q9K_FALSE;
}

Q9K_API uint32_t q9k_bitmap_allocate(uint8_t *bitmap, size_t byte_len,
                                     uint32_t first_bit, uint32_t count)
{
    uint32_t total_bits;
    uint32_t remaining;
    uint32_t actual;
    uint32_t i;

    if (bitmap == NULL || byte_len == 0U || count == 0U) {
        return 0U;
    }
    total_bits = q9k_bitmap_total_bits(byte_len);
    if (first_bit >= total_bits) {
        return 0U;
    }
    remaining = total_bits - first_bit;
    actual = (count < remaining) ? count : remaining;
    for (i = 0U; i < actual; ++i) {
        uint32_t bit = first_bit + i;
        size_t index = (size_t)(bit >> 3);
        bitmap[index] = (uint8_t)(bitmap[index] | q9k_bitmap_mask(bit));
    }
    return actual;
}

Q9K_API uint32_t q9k_bitmap_deallocate(uint8_t *bitmap, size_t byte_len,
                                       uint32_t first_bit, uint32_t count)
{
    uint32_t total_bits;
    uint32_t remaining;
    uint32_t actual;
    uint32_t i;

    if (bitmap == NULL || byte_len == 0U || count == 0U) {
        return 0U;
    }
    total_bits = q9k_bitmap_total_bits(byte_len);
    if (first_bit >= total_bits) {
        return 0U;
    }
    remaining = total_bits - first_bit;
    actual = (count < remaining) ? count : remaining;
    for (i = 0U; i < actual; ++i) {
        uint32_t bit = first_bit + i;
        size_t index = (size_t)(bit >> 3);
        bitmap[index] = (uint8_t)(bitmap[index] & (uint8_t)(~q9k_bitmap_mask(bit)));
    }
    return actual;
}

Q9K_API int q9k_bitmap_search(const uint8_t *bitmap, size_t byte_len,
                              uint32_t first_bit, uint32_t count,
                              uint32_t *out_start, uint32_t *out_count)
{
    uint32_t total_bits;
    uint32_t bit;
    uint32_t run_start = 0U;
    uint32_t run_length = 0U;
    uint32_t best_start = 0U;
    uint32_t best_length = 0U;

    if (out_start != NULL) {
        *out_start = 0U;
    }
    if (out_count != NULL) {
        *out_count = 0U;
    }
    if (bitmap == NULL || byte_len == 0U) {
        return Q9K_FALSE;
    }
    total_bits = q9k_bitmap_total_bits(byte_len);
    if (first_bit >= total_bits) {
        return Q9K_FALSE;
    }

    for (bit = first_bit; bit < total_bits; ++bit) {
        if ((bitmap[(size_t)(bit >> 3)] & q9k_bitmap_mask(bit)) != 0U) {
            run_length = 0U;
            continue;
        }
        if (run_length == 0U) {
            run_start = bit;
        }
        ++run_length;
        if (run_length > best_length) {
            best_start = run_start;
            best_length = run_length;
        }
        if (count != 0U && run_length >= count) {
            if (out_start != NULL) {
                *out_start = run_start;
            }
            if (out_count != NULL) {
                *out_count = count;
            }
            return Q9K_TRUE;
        }
    }

    if (out_start != NULL) {
        *out_start = best_start;
    }
    if (out_count != NULL) {
        *out_count = best_length;
    }
    return Q9K_FALSE;
}
