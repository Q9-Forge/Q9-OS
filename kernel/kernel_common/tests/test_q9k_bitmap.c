/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_bitmap.c
 *
 * Description:  Host unit tests for kernel_common/q9k_bitmap.{h,c}: MSB-first bit ordering,
 *               cross-byte allocation/deallocation, first-fit search, largest-free-block failure
 *               reporting, NULL/empty/out-of-bounds guards and overflow safety.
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

#include <stdio.h>
#include <string.h>

#include "q9k_bitmap.h"

static int g_failures = 0;
static int g_checks = 0;

static void check_u32(const char *label, uint32_t got, uint32_t want)
{
    ++g_checks;
    if (got != want) {
        printf("FAIL: %s (got 0x%08lX / %lu, want 0x%08lX / %lu)\n",
               label, (unsigned long)got, (unsigned long)got,
               (unsigned long)want, (unsigned long)want);
        ++g_failures;
    }
}

static void test_bit_order_and_mask(void)
{
    uint8_t map[4];

    check_u32("mask bit 0 == 0x80", (uint32_t)q9k_bitmap_mask(0U), 0x80U);
    check_u32("mask bit 1 == 0x40", (uint32_t)q9k_bitmap_mask(1U), 0x40U);
    check_u32("mask bit 7 == 0x01", (uint32_t)q9k_bitmap_mask(7U), 0x01U);
    check_u32("mask bit 8 == 0x80", (uint32_t)q9k_bitmap_mask(8U), 0x80U);
    check_u32("mask bit 31 == 0x01", (uint32_t)q9k_bitmap_mask(31U), 0x01U);

    memset(map, 0, sizeof(map));
    check_u32("alloc bit 0 count", q9k_bitmap_allocate(map, sizeof(map), 0U, 1U), 1U);
    check_u32("bit 0 -> byte 0 = 0x80", (uint32_t)map[0], 0x80U);
    check_u32("test bit 0 == TRUE", (uint32_t)q9k_bitmap_test(map, sizeof(map), 0U), Q9K_TRUE);
    check_u32("test bit 1 == FALSE", (uint32_t)q9k_bitmap_test(map, sizeof(map), 1U), Q9K_FALSE);

    memset(map, 0, sizeof(map));
    check_u32("alloc bit 7 count", q9k_bitmap_allocate(map, sizeof(map), 7U, 1U), 1U);
    check_u32("bit 7 -> byte 0 = 0x01", (uint32_t)map[0], 0x01U);

    memset(map, 0, sizeof(map));
    check_u32("alloc bit 8 count", q9k_bitmap_allocate(map, sizeof(map), 8U, 1U), 1U);
    check_u32("bit 8 -> byte 0 untouched", (uint32_t)map[0], 0x00U);
    check_u32("bit 8 -> byte 1 = 0x80", (uint32_t)map[1], 0x80U);
}

static void test_allocate_deallocate(void)
{
    uint8_t map[8];

    memset(map, 0, sizeof(map));
    check_u32("alloc 8 bits from 4", q9k_bitmap_allocate(map, sizeof(map), 4U, 8U), 8U);
    check_u32("cross-byte low half byte 0", (uint32_t)map[0], 0x0FU);
    check_u32("cross-byte high half byte 1", (uint32_t)map[1], 0xF0U);
    check_u32("byte 2 untouched", (uint32_t)map[2], 0x00U);

    /* Overlapping allocate sets rather than toggles. */
    memset(map, 0, sizeof(map));
    (void)q9k_bitmap_allocate(map, sizeof(map), 0U, 2U);
    (void)q9k_bitmap_allocate(map, sizeof(map), 1U, 2U);
    check_u32("overlap alloc -> 0xE0", (uint32_t)map[0], 0xE0U);

    /* Zero count is a no-op. */
    check_u32("alloc count 0 -> 0", q9k_bitmap_allocate(map, sizeof(map), 3U, 0U), 0U);
    check_u32("alloc count 0 unchanged", (uint32_t)map[0], 0xE0U);

    /* Deallocate across byte border. */
    memset(map, 0xFF, sizeof(map));
    check_u32("dealloc 8 bits from 4", q9k_bitmap_deallocate(map, sizeof(map), 4U, 8U), 8U);
    check_u32("dealloc byte 0 = 0xF0", (uint32_t)map[0], 0xF0U);
    check_u32("dealloc byte 1 = 0x0F", (uint32_t)map[1], 0x0FU);
    check_u32("dealloc byte 2 = 0xFF", (uint32_t)map[2], 0xFFU);

    /* Clamp at end of bitmap and guard uint32_t overflow (first_bit + count). */
    memset(map, 0, sizeof(map));
    check_u32("alloc clamps past end",
              q9k_bitmap_allocate(map, sizeof(map), 60U, 100U), 4U);
    check_u32("clamped last nibble set", (uint32_t)map[7], 0x0FU);
    check_u32("alloc overflow count clamped",
              q9k_bitmap_allocate(map, sizeof(map), 62U, (uint32_t)0xFFFFFFFFUL), 2U);
    check_u32("dealloc clamps past end",
              q9k_bitmap_deallocate(map, sizeof(map), 60U, (uint32_t)0xFFFFFFFFUL), 4U);
    check_u32("clamped last nibble cleared", (uint32_t)map[7], 0x00U);

    /* Out-of-bounds start bit and NULL/zero guards. */
    check_u32("alloc start == total_bits", q9k_bitmap_allocate(map, sizeof(map), 64U, 1U), 0U);
    check_u32("alloc NULL bitmap", q9k_bitmap_allocate(NULL, 8U, 0U, 4U), 0U);
    check_u32("alloc byte_len == 0", q9k_bitmap_allocate(map, 0U, 0U, 4U), 0U);
    check_u32("dealloc NULL bitmap", q9k_bitmap_deallocate(NULL, 8U, 0U, 4U), 0U);
    check_u32("test NULL bitmap", (uint32_t)q9k_bitmap_test(NULL, 8U, 0U), Q9K_FALSE);
    check_u32("test byte_len == 0", (uint32_t)q9k_bitmap_test(map, 0U, 0U), Q9K_FALSE);
    check_u32("test out of bounds", (uint32_t)q9k_bitmap_test(map, sizeof(map), 64U), Q9K_FALSE);
}

static void test_search(void)
{
    uint8_t map[8];
    uint32_t start = 99U;
    uint32_t count = 99U;

    /* Empty bitmap: finds immediately at start. */
    memset(map, 0, sizeof(map));
    check_u32("empty search ok",
              (uint32_t)q9k_bitmap_search(map, sizeof(map), 0U, 4U, &start, &count), Q9K_TRUE);
    check_u32("empty search start == 0", start, 0U);
    check_u32("empty search count == 4", count, 4U);

    /* Respects first_bit even when earlier bits are free. */
    check_u32("offset search ok",
              (uint32_t)q9k_bitmap_search(map, sizeof(map), 20U, 4U, &start, &count), Q9K_TRUE);
    check_u32("offset search start == 20", start, 20U);

    /* Skips leading allocated bits and too-short gaps; picks first-fit, not largest. */
    (void)q9k_bitmap_allocate(map, sizeof(map), 0U, 2U);
    (void)q9k_bitmap_allocate(map, sizeof(map), 5U, 1U); /* gap 2..4 = 3 bits */
    (void)q9k_bitmap_allocate(map, sizeof(map), 10U, 1U); /* gap 6..9 = 4 bits; 11..63 = 53 bits */
    check_u32("first-fit skips 3-bit gap",
              (uint32_t)q9k_bitmap_search(map, sizeof(map), 0U, 4U, &start, &count), Q9K_TRUE);
    check_u32("first-fit picks 6..9 not 11..63", start, 6U);
    check_u32("first-fit count == 4", count, 4U);

    /* Failure reports largest free block (Q$SchBit convention). */
    memset(map, 0xFF, sizeof(map));
    (void)q9k_bitmap_deallocate(map, sizeof(map), 10U, 3U);
    (void)q9k_bitmap_deallocate(map, sizeof(map), 40U, 2U);
    check_u32("not found returns FALSE",
              (uint32_t)q9k_bitmap_search(map, sizeof(map), 0U, 8U, &start, &count), Q9K_FALSE);
    check_u32("largest free start == 10", start, 10U);
    check_u32("largest free count == 3", count, 3U);

    /* count == 0 queries largest free block and returns FALSE. */
    check_u32("count == 0 returns FALSE",
              (uint32_t)q9k_bitmap_search(map, sizeof(map), 0U, 0U, &start, &count), Q9K_FALSE);
    check_u32("count == 0 start == 10", start, 10U);
    check_u32("count == 0 count == 3", count, 3U);

    /* Full bitmap -> 0/0. */
    memset(map, 0xFF, sizeof(map));
    check_u32("full bitmap returns FALSE",
              (uint32_t)q9k_bitmap_search(map, sizeof(map), 0U, 1U, &start, &count), Q9K_FALSE);
    check_u32("full bitmap start == 0", start, 0U);
    check_u32("full bitmap count == 0", count, 0U);

    /* Optional NULL out pointers and invalid inputs. */
    memset(map, 0, sizeof(map));
    check_u32("NULL out pointers ok",
              (uint32_t)q9k_bitmap_search(map, sizeof(map), 0U, 4U, NULL, NULL), Q9K_TRUE);
    check_u32("NULL bitmap fails",
              (uint32_t)q9k_bitmap_search(NULL, sizeof(map), 0U, 1U, &start, &count), Q9K_FALSE);
    check_u32("NULL bitmap count == 0", count, 0U);
    check_u32("empty byte_len fails",
              (uint32_t)q9k_bitmap_search(map, 0U, 0U, 1U, &start, &count), Q9K_FALSE);
    check_u32("first_bit >= total_bits fails",
              (uint32_t)q9k_bitmap_search(map, sizeof(map), 64U, 1U, &start, &count), Q9K_FALSE);
}

int main(void)
{
    test_bit_order_and_mask();
    test_allocate_deallocate();
    test_search();

    if (g_failures != 0) {
        printf("test_q9k_bitmap: %d FAILED (%d checks)\n", g_failures, g_checks);
        return 1;
    }
    printf("test_q9k_bitmap: %d checks OK\n", g_checks);
    return 0;
}
