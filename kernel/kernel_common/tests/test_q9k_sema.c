/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_sema.c
 *
 * Description:  Host unit tests for kernel_common/q9k_sema.{h,c}: saturating queue length
 *               counters, counting/non-counting acquire/release/try/abort transitions, underflow
 *               detection and portable Q9K_Sema FIFO waiter lifecycle.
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

#include "q9k_sema.h"

static int g_failures = 0;
static int g_checks = 0;

static void check_u32(const char *label, uint32_t got, uint32_t want)
{
    ++g_checks;
    if (got != want) {
        printf("FAIL: %s (got %lu, want %lu)\n", label,
               (unsigned long)got, (unsigned long)want);
        ++g_failures;
    }
}

static void test_low_level_transitions(void)
{
    uint32_t val = 0U;
    uint32_t cnt = 0U;

    /* Queue length saturation & clamping. */
    check_u32("qlen_inc 0 -> 1", q9k_sema_qlen_inc(0U), 1U);
    check_u32("qlen_inc MAX saturates", q9k_sema_qlen_inc(0xFFFFFFFFU), 0xFFFFFFFFU);
    check_u32("qlen_dec 1 -> 0", q9k_sema_qlen_dec(1U), 0U);
    check_u32("qlen_dec 0 clamps", q9k_sema_qlen_dec(0U), 0U);

    /* Try acquire. */
    check_u32("try_acquire free -> TRUE", (uint32_t)q9k_sema_try_acquire(&val, &cnt), Q9K_TRUE);
    check_u32("try_acquire sets val=1", val, 1U);
    check_u32("try_acquire sets cnt=1", cnt, 1U);
    check_u32("try_acquire busy -> FALSE", (uint32_t)q9k_sema_try_acquire(&val, &cnt), Q9K_FALSE);
    check_u32("try_acquire busy leaves cnt=1", cnt, 1U);

    /* Acquire step (counting) when busy increments use_count and returns FALSE. */
    check_u32("acquire_step busy -> FALSE",
              (uint32_t)q9k_sema_acquire_step(&val, &cnt, 1), Q9K_FALSE);
    check_u32("acquire_step busy cnt=2", cnt, 2U);

    /* Abort wait decrements use_count. */
    q9k_sema_abort_wait(&cnt, 1);
    check_u32("abort_wait cnt=1", cnt, 1U);

    /* Release with waiter keeps value=1; release without waiter clears value=0. */
    check_u32("release with waiter ok",
              (uint32_t)q9k_sema_release_step(&val, &cnt, 1, 1), Q9K_TRUE);
    check_u32("release with waiter val=1", val, 1U);
    check_u32("release with waiter cnt=0", cnt, 0U);

    /* Release when cnt==0 reports underflow (FALSE) and keeps cnt=0. */
    check_u32("release underflow -> FALSE",
              (uint32_t)q9k_sema_release_step(&val, &cnt, 1, 0), Q9K_FALSE);
    check_u32("release underflow val=0", val, 0U);
    check_u32("release underflow cnt=0", cnt, 0U);

    /* Non-counting mode: 0xFFFFFFFF use_count resets to 0 and returns FALSE. */
    cnt = 0xFFFFFFFFU;
    check_u32("non-counting underflow -> FALSE",
              (uint32_t)q9k_sema_release_step(&val, &cnt, 0, 0), Q9K_FALSE);
    check_u32("non-counting resets cnt=0", cnt, 0U);
}

static void test_portable_sema(void)
{
    Q9K_Sema s;
    Q9K_QLink w1;
    Q9K_QLink w2;
    Q9K_QLink *woken = NULL;

    q9k_sema_init(&s);
    q9k_qlink_init(&w1);
    q9k_qlink_init(&w2);

    check_u32("try_lock free", (uint32_t)q9k_sema_try_lock(&s), Q9K_TRUE);
    check_u32("try_lock busy", (uint32_t)q9k_sema_try_lock(&s), Q9K_FALSE);

    /* Two waiters enqueue in FIFO order. */
    check_u32("w1 blocks", (uint32_t)q9k_sema_lock_or_enqueue(&s, &w1), Q9K_FALSE);
    check_u32("w2 blocks", (uint32_t)q9k_sema_lock_or_enqueue(&s, &w2), Q9K_FALSE);
    check_u32("queue_length == 2", s.queue_length, 2U);
    check_u32("use_count == 3", s.use_count, 3U);

    /* Cancel w1 before unlock: w2 becomes first waiter. */
    q9k_sema_cancel_waiter(&s, &w1);
    check_u32("w1 unlinked", (uint32_t)q9k_qlink_empty(&w1), Q9K_TRUE);
    check_u32("queue_length == 1", s.queue_length, 1U);
    check_u32("use_count == 2", s.use_count, 2U);

    /* Unlock wakes w2 and keeps value == 1. */
    check_u32("unlock wakes w2", (uint32_t)q9k_sema_unlock(&s, &woken), Q9K_TRUE);
    check_u32("woken == &w2", (woken == &w2) ? 1U : 0U, 1U);
    check_u32("value stays 1", s.value, 1U);
    check_u32("queue_length == 0", s.queue_length, 0U);

    /* Final unlock releases completely. */
    check_u32("final unlock ok", (uint32_t)q9k_sema_unlock(&s, &woken), Q9K_TRUE);
    check_u32("no waiter woken", (woken == NULL) ? 1U : 0U, 1U);
    check_u32("value == 0", s.value, 0U);
    check_u32("use_count == 0", s.use_count, 0U);

    /* NULL safety. */
    q9k_sema_init(NULL);
    check_u32("NULL try_lock", (uint32_t)q9k_sema_try_lock(NULL), Q9K_FALSE);
    check_u32("NULL unlock", (uint32_t)q9k_sema_unlock(NULL, &woken), Q9K_FALSE);
}

int main(void)
{
    test_low_level_transitions();
    test_portable_sema();

    if (g_failures != 0) {
        printf("test_q9k_sema: %d FAILED (%d checks)\n", g_failures, g_checks);
        return 1;
    }
    printf("test_q9k_sema: %d checks OK\n", g_checks);
    return 0;
}
