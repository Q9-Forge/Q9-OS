/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_event.c
 *
 * Description:  Host unit tests for kernel_common/q9k_event.{h,c}: signed 32-bit saturating
 *               addition (INT32_MIN/INT32_MAX/0/overflow), 16-bit increment sign extension,
 *               inclusive signed range checks (normal, negative, inverted, extreme bounds) and
 *               case-sensitive / case-insensitive event name matching.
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

#include "q9k_event.h"

static int g_failures = 0;
static int g_checks = 0;

static void check_i32(const char *label, int32_t got, int32_t want)
{
    ++g_checks;
    if (got != want) {
        printf("FAIL: %s (got %ld, want %ld)\n", label, (long)got, (long)want);
        ++g_failures;
    }
}

static void check_u32(const char *label, uint32_t got, uint32_t want)
{
    ++g_checks;
    if (got != want) {
        printf("FAIL: %s (got %lu, want %lu)\n", label,
               (unsigned long)got, (unsigned long)want);
        ++g_failures;
    }
}

static void test_add_sat_and_sign_extend(void)
{
    /* Basic arithmetic. */
    check_i32("0 + 0", q9k_event_add_sat(0, 0), 0);
    check_i32("10 + 5", q9k_event_add_sat(10, 5), 15);
    check_i32("10 + -15", q9k_event_add_sat(10, -15), -5);
    check_i32("-10 + 10", q9k_event_add_sat(-10, 10), 0);

    /* Positive saturation at INT32_MAX. */
    check_i32("MAX + 0", q9k_event_add_sat(Q9K_EVENT_INT32_MAX, 0), Q9K_EVENT_INT32_MAX);
    check_i32("MAX + 1 saturates",
              q9k_event_add_sat(Q9K_EVENT_INT32_MAX, 1), Q9K_EVENT_INT32_MAX);
    check_i32("MAX + MAX saturates",
              q9k_event_add_sat(Q9K_EVENT_INT32_MAX, Q9K_EVENT_INT32_MAX), Q9K_EVENT_INT32_MAX);
    check_i32("(MAX-1) + 1 exact",
              q9k_event_add_sat(Q9K_EVENT_INT32_MAX - 1, 1), Q9K_EVENT_INT32_MAX);
    check_i32("(MAX-1) + 2 saturates",
              q9k_event_add_sat(Q9K_EVENT_INT32_MAX - 1, 2), Q9K_EVENT_INT32_MAX);

    /* Negative saturation at INT32_MIN. */
    check_i32("MIN + 0", q9k_event_add_sat(Q9K_EVENT_INT32_MIN, 0), Q9K_EVENT_INT32_MIN);
    check_i32("MIN + -1 saturates",
              q9k_event_add_sat(Q9K_EVENT_INT32_MIN, -1), Q9K_EVENT_INT32_MIN);
    check_i32("MIN + MIN saturates",
              q9k_event_add_sat(Q9K_EVENT_INT32_MIN, Q9K_EVENT_INT32_MIN), Q9K_EVENT_INT32_MIN);
    check_i32("(MIN+1) + -1 exact",
              q9k_event_add_sat(Q9K_EVENT_INT32_MIN + 1, -1), Q9K_EVENT_INT32_MIN);
    check_i32("(MIN+1) + -2 saturates",
              q9k_event_add_sat(Q9K_EVENT_INT32_MIN + 1, -2), Q9K_EVENT_INT32_MIN);

    /* Cross-sign extremes must NOT saturate. */
    check_i32("MAX + MIN == -1",
              q9k_event_add_sat(Q9K_EVENT_INT32_MAX, Q9K_EVENT_INT32_MIN), -1);
    check_i32("MIN + MAX == -1",
              q9k_event_add_sat(Q9K_EVENT_INT32_MIN, Q9K_EVENT_INT32_MAX), -1);
    check_i32("0 + MIN == MIN",
              q9k_event_add_sat(0, Q9K_EVENT_INT32_MIN), Q9K_EVENT_INT32_MIN);
    check_i32("-1 + MIN saturates",
              q9k_event_add_sat(-1, Q9K_EVENT_INT32_MIN), Q9K_EVENT_INT32_MIN);

    /* 16-bit sign extension. */
    check_i32("sext16 0x0000", q9k_event_sign_extend16(0x0000U), 0);
    check_i32("sext16 0x0001", q9k_event_sign_extend16(0x0001U), 1);
    check_i32("sext16 0x7FFF", q9k_event_sign_extend16(0x7FFFU), 32767);
    check_i32("sext16 0x8000", q9k_event_sign_extend16(0x8000U), -32768);
    check_i32("sext16 0xFFFF", q9k_event_sign_extend16(0xFFFFU), -1);
}

static void test_ranges_and_names(void)
{
    static const uint8_t stored[12] = { 'p', 'o', 'o', 'l', 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U };
    static const uint8_t caller_ok[8] = { 'p', 'o', 'o', 'l', ' ', 'x', 0U, 0U };
    static const uint8_t caller_long[8] = { 'p', 'o', 'o', 'l', '2', 0U, 0U, 0U };
    static const uint8_t caller_case[8] = { 'P', 'o', 'o', 'l', 0U, 0U, 0U, 0U };
    static const uint8_t too_long[13] = {
        'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 0U
    };

    /* Signed range checks. */
    check_u32("in_range 5 in [1..10]", (uint32_t)q9k_event_in_range(5, 1, 10), Q9K_TRUE);
    check_u32("in_range exact min", (uint32_t)q9k_event_in_range(1, 1, 10), Q9K_TRUE);
    check_u32("in_range exact max", (uint32_t)q9k_event_in_range(10, 1, 10), Q9K_TRUE);
    check_u32("in_range below min", (uint32_t)q9k_event_in_range(0, 1, 10), Q9K_FALSE);
    check_u32("in_range above max", (uint32_t)q9k_event_in_range(11, 1, 10), Q9K_FALSE);
    check_u32("in_range negative [-10..-1]", (uint32_t)q9k_event_in_range(-5, -10, -1), Q9K_TRUE);
    check_u32("in_range inverted [10..1] false", (uint32_t)q9k_event_in_range(5, 10, 1), Q9K_FALSE);
    check_u32("in_range full [MIN..MAX]",
              (uint32_t)q9k_event_in_range(0, Q9K_EVENT_INT32_MIN, Q9K_EVENT_INT32_MAX), Q9K_TRUE);
    check_u32("in_range MIN == MIN",
              (uint32_t)q9k_event_in_range(Q9K_EVENT_INT32_MIN,
                                           Q9K_EVENT_INT32_MIN, Q9K_EVENT_INT32_MIN), Q9K_TRUE);
    check_u32("in_range MAX == MAX",
              (uint32_t)q9k_event_in_range(Q9K_EVENT_INT32_MAX,
                                           Q9K_EVENT_INT32_MAX, Q9K_EVENT_INT32_MAX), Q9K_TRUE);

    /* Name chars, length and comparisons. */
    check_u32("name_char space false", (uint32_t)q9k_event_is_name_char((uint8_t)' '), Q9K_FALSE);
    check_u32("name_char 0x21 true", (uint32_t)q9k_event_is_name_char(0x21U), Q9K_TRUE);
    check_u32("name_char 0x7E true", (uint32_t)q9k_event_is_name_char(0x7EU), Q9K_TRUE);
    check_u32("name_char 0x7F false", (uint32_t)q9k_event_is_name_char(0x7FU), Q9K_FALSE);

    check_u32("name_len 'pool ' == 4", (uint32_t)q9k_event_name_len(caller_ok, 11U), 4U);
    check_u32("name_len too_long == 0", (uint32_t)q9k_event_name_len(too_long, 11U), 0U);
    check_u32("name_len NULL == 0", (uint32_t)q9k_event_name_len(NULL, 11U), 0U);

    check_u32("name_eq_cs matches space-term",
              (uint32_t)q9k_event_name_eq_cs(stored, caller_ok, 11U), Q9K_TRUE);
    check_u32("name_eq_cs rejects prefix",
              (uint32_t)q9k_event_name_eq_cs(stored, caller_long, 11U), Q9K_FALSE);
    check_u32("name_eq_cs case-sensitive",
              (uint32_t)q9k_event_name_eq_cs(stored, caller_case, 11U), Q9K_FALSE);
    check_u32("name_eq_cs NULL false",
              (uint32_t)q9k_event_name_eq_cs(NULL, caller_ok, 11U), Q9K_FALSE);

    check_u32("name_eq_ci ignores case",
              (uint32_t)q9k_event_name_eq_ci("Printers", "PRINTERS"), Q9K_TRUE);
    check_u32("name_eq_ci rejects diff len",
              (uint32_t)q9k_event_name_eq_ci("pool", "pool2"), Q9K_FALSE);
    check_u32("name_eq_ci NULL false",
              (uint32_t)q9k_event_name_eq_ci(NULL, "pool"), Q9K_FALSE);
}

int main(void)
{
    test_add_sat_and_sign_extend();
    test_ranges_and_names();

    if (g_failures != 0) {
        printf("test_q9k_event: %d FAILED (%d checks)\n", g_failures, g_checks);
        return 1;
    }
    printf("test_q9k_event: %d checks OK\n", g_checks);
    return 0;
}
