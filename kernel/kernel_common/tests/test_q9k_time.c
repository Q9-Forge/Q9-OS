/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_time.c
 *
 * Description:  Host unit tests for kernel_common/q9k_time.{h,c}: raw ticks, 1/256-second floor
 *               and ceil conversions, Q$Sleep decoding (infinite, yield, n-1 ticks, fractional
 *               clamping), hz == 0/100/256/1000/UINT32_MAX, and 32-bit overflow saturation.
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

#include "q9k_time.h"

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

static void test_interval_conversions(void)
{
    /* Raw tick intervals (bit 31 clear) pass through unchanged regardless of hz. */
    check_u32("floor raw 0", q9k_time_interval_to_ticks_floor(0U, 100U), 0U);
    check_u32("floor raw 1", q9k_time_interval_to_ticks_floor(1U, 100U), 1U);
    check_u32("floor raw 2", q9k_time_interval_to_ticks_floor(2U, 100U), 2U);
    check_u32("floor raw max", q9k_time_interval_to_ticks_floor(0x7FFFFFFFU, 0U), 0x7FFFFFFFU);
    check_u32("ceil raw 0", q9k_time_interval_to_ticks_ceil(0U, 100U), 0U);
    check_u32("ceil raw 1234", q9k_time_interval_to_ticks_ceil(1234U, 0U), 1234U);

    /* Bit 31 set with magnitude 0 or hz == 0 yields 0. */
    check_u32("floor 0x80000000 hz=100", q9k_time_interval_to_ticks_floor(0x80000000U, 100U), 0U);
    check_u32("ceil 0x80000000 hz=100", q9k_time_interval_to_ticks_ceil(0x80000000U, 100U), 0U);
    check_u32("floor 0x80000100 hz=0", q9k_time_interval_to_ticks_floor(0x80000100U, 0U), 0U);
    check_u32("ceil 0x80000100 hz=0", q9k_time_interval_to_ticks_ceil(0x80000100U, 0U), 0U);

    /* Exact and fractional conversions at hz = 100, 256, 1000. */
    check_u32("floor 1/256s @100Hz", q9k_time_interval_to_ticks_floor(0x80000001U, 100U), 0U);
    check_u32("ceil 1/256s @100Hz", q9k_time_interval_to_ticks_ceil(0x80000001U, 100U), 1U);
    check_u32("floor 3/256s @100Hz", q9k_time_interval_to_ticks_floor(0x80000003U, 100U), 1U);
    check_u32("ceil 3/256s @100Hz", q9k_time_interval_to_ticks_ceil(0x80000003U, 100U), 2U);
    check_u32("floor 64/256s @100Hz", q9k_time_interval_to_ticks_floor(0x80000040U, 100U), 25U);
    check_u32("ceil 64/256s @100Hz", q9k_time_interval_to_ticks_ceil(0x80000040U, 100U), 25U);
    check_u32("floor 1s @100Hz", q9k_time_interval_to_ticks_floor(0x80000100U, 100U), 100U);
    check_u32("ceil 1s @100Hz", q9k_time_interval_to_ticks_ceil(0x80000100U, 100U), 100U);
    check_u32("floor 1/256s @256Hz", q9k_time_interval_to_ticks_floor(0x80000001U, 256U), 1U);
    check_u32("ceil 1/256s @256Hz", q9k_time_interval_to_ticks_ceil(0x80000001U, 256U), 1U);
    check_u32("floor 1s @256Hz", q9k_time_interval_to_ticks_floor(0x80000100U, 256U), 256U);
    check_u32("floor 1/256s @1000Hz", q9k_time_interval_to_ticks_floor(0x80000001U, 1000U), 3U);
    check_u32("ceil 1/256s @1000Hz", q9k_time_interval_to_ticks_ceil(0x80000001U, 1000U), 4U);
    check_u32("floor 1s @1000Hz", q9k_time_interval_to_ticks_floor(0x80000100U, 1000U), 1000U);
    check_u32("ceil 1s @1000Hz", q9k_time_interval_to_ticks_ceil(0x80000100U, 1000U), 1000U);

    /* Large magnitudes and saturation boundaries (no 32-bit wraparound). */
    check_u32("floor 0xFFFFFFFF @100Hz",
              q9k_time_interval_to_ticks_floor(0xFFFFFFFFU, 100U), 838860799U);
    check_u32("ceil 0xFFFFFFFF @100Hz",
              q9k_time_interval_to_ticks_ceil(0xFFFFFFFFU, 100U), 838860800U);
    check_u32("floor 0xFFFFFFFF @256Hz",
              q9k_time_interval_to_ticks_floor(0xFFFFFFFFU, 256U), 0x7FFFFFFFU);
    check_u32("ceil 0xFFFFFFFF @256Hz",
              q9k_time_interval_to_ticks_ceil(0xFFFFFFFFU, 256U), 0x7FFFFFFFU);
    check_u32("floor 0xFFFFFFFF @1000Hz saturates",
              q9k_time_interval_to_ticks_floor(0xFFFFFFFFU, 1000U), Q9K_TIME_MAX_TICKS);
    check_u32("ceil 0xFFFFFFFF @1000Hz saturates",
              q9k_time_interval_to_ticks_ceil(0xFFFFFFFFU, 1000U), Q9K_TIME_MAX_TICKS);
    check_u32("floor 0xFFFFFFFF @UINT32_MAX saturates",
              q9k_time_interval_to_ticks_floor(0xFFFFFFFFU, 0xFFFFFFFFU), Q9K_TIME_MAX_TICKS);
    check_u32("ceil 0xFFFFFFFF @UINT32_MAX saturates",
              q9k_time_interval_to_ticks_ceil(0xFFFFFFFFU, 0xFFFFFFFFU), Q9K_TIME_MAX_TICKS);
    /* 1/256s at hz = UINT32_MAX: floor(0xFFFFFFFF / 256) = 0xFFFFFF, ceil = 0x1000000. */
    check_u32("floor 1/256s @UINT32_MAX",
              q9k_time_interval_to_ticks_floor(0x80000001U, 0xFFFFFFFFU), 0x00FFFFFFU);
    check_u32("ceil 1/256s @UINT32_MAX",
              q9k_time_interval_to_ticks_ceil(0x80000001U, 0xFFFFFFFFU), 0x01000000U);
}

static void test_sleep_decoding(void)
{
    uint32_t ticks = 99U;

    /* Infinite sleep requests. */
    check_u32("sleep 0 -> infinite", (uint32_t)q9k_sleep_ticks(0U, 100U, &ticks), Q9K_FALSE);
    check_u32("sleep 0 sets out=0", ticks, 0U);
    ticks = 99U;
    check_u32("sleep 0x80000000 -> infinite",
              (uint32_t)q9k_sleep_ticks(0x80000000U, 100U, &ticks), Q9K_FALSE);
    check_u32("sleep 0x80000000 sets out=0", ticks, 0U);

    /* Raw tick sleep (n - 1 semantics). */
    check_u32("sleep 1 -> finite", (uint32_t)q9k_sleep_ticks(1U, 100U, &ticks), Q9K_TRUE);
    check_u32("sleep 1 -> yield (0)", ticks, 0U);
    check_u32("sleep 2 -> finite", (uint32_t)q9k_sleep_ticks(2U, 100U, &ticks), Q9K_TRUE);
    check_u32("sleep 2 -> 1 tick", ticks, 1U);
    check_u32("sleep 0x7FFFFFFF -> 0x7FFFFFFE",
              (uint32_t)q9k_sleep_ticks(0x7FFFFFFFU, 100U, &ticks), Q9K_TRUE);
    check_u32("sleep 0x7FFFFFFF value", ticks, 2147483646U);

    /* Fractional sleep requests (matching ARM64 sleep_test.py). */
    check_u32("sleep 0x80000001 @100Hz finite",
              (uint32_t)q9k_sleep_ticks(0x80000001U, 100U, &ticks), Q9K_TRUE);
    check_u32("sleep 0x80000001 @100Hz -> 0", ticks, 0U);
    check_u32("sleep 0x80000003 @100Hz -> 0",
              (uint32_t)q9k_sleep_ticks(0x80000003U, 100U, &ticks), Q9K_TRUE);
    check_u32("sleep 0x80000003 @100Hz val", ticks, 0U);
    check_u32("sleep 0x80000040 @100Hz -> 24",
              (uint32_t)q9k_sleep_ticks(0x80000040U, 100U, &ticks), Q9K_TRUE);
    check_u32("sleep 0x80000040 @100Hz val", ticks, 24U);
    check_u32("sleep 0x80000100 @100Hz -> 99",
              (uint32_t)q9k_sleep_ticks(0x80000100U, 100U, &ticks), Q9K_TRUE);
    check_u32("sleep 0x80000100 @100Hz val", ticks, 99U);
    check_u32("sleep 0x80000100 @60Hz -> 59",
              (uint32_t)q9k_sleep_ticks(0x80000100U, 60U, &ticks), Q9K_TRUE);
    check_u32("sleep 0x80000100 @60Hz val", ticks, 59U);
    check_u32("sleep 0xFFFFFFFF @100Hz -> 838860798",
              (uint32_t)q9k_sleep_ticks(0xFFFFFFFFU, 100U, &ticks), Q9K_TRUE);
    check_u32("sleep 0xFFFFFFFF @100Hz val", ticks, 838860798U);
    check_u32("sleep 0xFFFFFFFF @UINT32_MAX saturates",
              (uint32_t)q9k_sleep_ticks(0xFFFFFFFFU, 0xFFFFFFFFU, &ticks), Q9K_TRUE);
    check_u32("sleep 0xFFFFFFFF @UINT32_MAX val", ticks, 4294967294U);

    /* hz == 0 with non-zero fractional request clamps to 1 -> 0 wait ticks, and NULL out_ticks. */
    check_u32("sleep 0x80000001 @0Hz finite",
              (uint32_t)q9k_sleep_ticks(0x80000001U, 0U, &ticks), Q9K_TRUE);
    check_u32("sleep 0x80000001 @0Hz -> 0", ticks, 0U);
    check_u32("sleep NULL out_ticks ok",
              (uint32_t)q9k_sleep_ticks(4U, 100U, NULL), Q9K_TRUE);
    check_u32("sleep infinite NULL out_ticks ok",
              (uint32_t)q9k_sleep_ticks(0U, 100U, NULL), Q9K_FALSE);
}

int main(void)
{
    test_interval_conversions();
    test_sleep_decoding();

    if (g_failures != 0) {
        printf("test_q9k_time: %d FAILED (%d checks)\n", g_failures, g_checks);
        return 1;
    }
    printf("test_q9k_time: %d checks OK\n", g_checks);
    return 0;
}
