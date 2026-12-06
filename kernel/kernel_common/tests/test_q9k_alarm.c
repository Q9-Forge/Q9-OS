/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_alarm.c
 *
 * Description:  Host unit tests for kernel_common/q9k_alarm.{h,c}: one-shot and cyclic tick
 *               countdown, wrap-safe 32-bit deadline comparison (0xFFFFFFFE -> 0x00000002),
 *               absolute day/second due checks, midnight rollover, past/immediate targets and
 *               32-bit overflow saturation.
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

#include "q9k_alarm.h"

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

static void test_tick_step(void)
{
    uint32_t rem = 3U;
    int active = 0;

    /* One-shot alarm: 3 -> 2 -> 1 -> fire (inactive). */
    check_u32("oneshot tick 1 not fired",
              (uint32_t)q9k_alarm_tick_step(&rem, 0U, &active), Q9K_FALSE);
    check_u32("oneshot rem == 2", rem, 2U);
    check_u32("oneshot active", (uint32_t)active, Q9K_TRUE);

    check_u32("oneshot tick 2 not fired",
              (uint32_t)q9k_alarm_tick_step(&rem, 0U, &active), Q9K_FALSE);
    check_u32("oneshot rem == 1", rem, 1U);

    check_u32("oneshot tick 3 fires",
              (uint32_t)q9k_alarm_tick_step(&rem, 0U, &active), Q9K_TRUE);
    check_u32("oneshot rem == 0", rem, 0U);
    check_u32("oneshot inactive", (uint32_t)active, Q9K_FALSE);

    /* Already 0 / NULL does not fire. */
    check_u32("zero rem no fire",
              (uint32_t)q9k_alarm_tick_step(&rem, 5U, &active), Q9K_FALSE);
    check_u32("NULL rem no fire",
              (uint32_t)q9k_alarm_tick_step(NULL, 5U, &active), Q9K_FALSE);

    /* Cyclic alarm: 2 -> 1 -> fire + reload 5. */
    rem = 2U;
    check_u32("cyclic tick 1 not fired",
              (uint32_t)q9k_alarm_tick_step(&rem, 5U, &active), Q9K_FALSE);
    check_u32("cyclic tick 2 fires",
              (uint32_t)q9k_alarm_tick_step(&rem, 5U, &active), Q9K_TRUE);
    check_u32("cyclic reloaded to 5", rem, 5U);
    check_u32("cyclic stays active", (uint32_t)active, Q9K_TRUE);
}

static void test_deadline_and_abs(void)
{
    uint32_t ticks = 99U;

    /* Wrap-safe 32-bit deadline comparison. */
    check_u32("due == now -> TRUE", (uint32_t)q9k_alarm_deadline_due(100U, 100U), Q9K_TRUE);
    check_u32("due < now -> TRUE", (uint32_t)q9k_alarm_deadline_due(99U, 100U), Q9K_TRUE);
    check_u32("due > now -> FALSE", (uint32_t)q9k_alarm_deadline_due(101U, 100U), Q9K_FALSE);
    check_u32("wrap past: 0xFFFFFFFE vs 0x00000002 -> TRUE",
              (uint32_t)q9k_alarm_deadline_due(0xFFFFFFFEU, 0x00000002U), Q9K_TRUE);
    check_u32("wrap future: 0x00000002 vs 0xFFFFFFFE -> FALSE",
              (uint32_t)q9k_alarm_deadline_due(0x00000002U, 0xFFFFFFFEU), Q9K_FALSE);

    /* Absolute day/second due checks. */
    check_u32("abs future day -> FALSE",
              (uint32_t)q9k_alarm_abs_due(2440588U, 0U, 2440587U, 86399U), Q9K_FALSE);
    check_u32("abs same day earlier -> FALSE",
              (uint32_t)q9k_alarm_abs_due(2440587U, 100U, 2440587U, 99U), Q9K_FALSE);
    check_u32("abs exact match -> TRUE",
              (uint32_t)q9k_alarm_abs_due(2440587U, 100U, 2440587U, 100U), Q9K_TRUE);
    check_u32("abs past day -> TRUE",
              (uint32_t)q9k_alarm_abs_due(2440586U, 86399U, 2440587U, 0U), Q9K_TRUE);

    /* Absolute time -> ticks conversion. */
    check_u32("abs_to_ticks same day +10s @100Hz",
              (uint32_t)q9k_alarm_abs_to_ticks(2440587U, 110U, 2440587U, 100U, 100U, &ticks),
              Q9K_TRUE);
    check_u32("abs_to_ticks +10s val", ticks, 1000U);

    /* Midnight rollover: 23:59:50 -> next day 00:00:05 = 15s = 1500 ticks @100Hz. */
    check_u32("abs_to_ticks midnight rollover",
              (uint32_t)q9k_alarm_abs_to_ticks(2440588U, 5U, 2440587U, 86390U, 100U, &ticks),
              Q9K_TRUE);
    check_u32("abs_to_ticks midnight val", ticks, 1500U);

    /* Past / immediate target -> 0 ticks. */
    ticks = 77U;
    check_u32("abs_to_ticks past -> ok",
              (uint32_t)q9k_alarm_abs_to_ticks(2440586U, 0U, 2440587U, 0U, 100U, &ticks),
              Q9K_TRUE);
    check_u32("abs_to_ticks past -> 0", ticks, 0U);

    /* Saturation on huge span (1000 days @100Hz = 8.64e9 ticks > UINT32_MAX). */
    check_u32("abs_to_ticks huge span ok",
              (uint32_t)q9k_alarm_abs_to_ticks(2441587U, 0U, 2440587U, 0U, 100U, &ticks),
              Q9K_TRUE);
    check_u32("abs_to_ticks huge span saturates", ticks, Q9K_TIME_MAX_TICKS);

    /* Huge days_diff overflow guard (days_diff * 86400 > UINT32_MAX). */
    check_u32("abs_to_ticks days overflow ok",
              (uint32_t)q9k_alarm_abs_to_ticks(3000000U, 0U, 2440587U, 0U, 1U, &ticks),
              Q9K_TRUE);
    check_u32("abs_to_ticks days overflow saturates", ticks, Q9K_TIME_MAX_TICKS);

    /* Invalid seconds >= 86400 rejected. */
    check_u32("abs_to_ticks bad target_sec",
              (uint32_t)q9k_alarm_abs_to_ticks(2440587U, 86400U, 2440587U, 0U, 100U, &ticks),
              Q9K_FALSE);
    check_u32("abs_to_ticks bad now_sec",
              (uint32_t)q9k_alarm_abs_to_ticks(2440587U, 0U, 2440587U, 86400U, 100U, &ticks),
              Q9K_FALSE);
}

int main(void)
{
    test_tick_step();
    test_deadline_and_abs();

    if (g_failures != 0) {
        printf("test_q9k_alarm: %d FAILED (%d checks)\n", g_failures, g_checks);
        return 1;
    }
    printf("test_q9k_alarm: %d checks OK\n", g_checks);
    return 0;
}
