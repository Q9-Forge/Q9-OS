/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_sig.c
 *
 * Description:  Host unit tests for kernel_common/q9k_sig.{h,c}: OS-9 signal classification
 *               (KILL, WAKE, system <= 31, user >= 32, maskable), Q$SigMask level arithmetic,
 *               reserved-slot admission policy, FIFO ring buffer wrap-around, deliverable pop
 *               under mask, matching removal and NULL/capacity-0 guards.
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

#include "q9k_sig.h"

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

static void test_classification_and_mask(void)
{
    check_u32("KILL is kill", (uint32_t)q9k_sig_is_kill(Q9K_SIG_KILL), Q9K_TRUE);
    check_u32("WAKE not kill", (uint32_t)q9k_sig_is_kill(Q9K_SIG_WAKE), Q9K_FALSE);
    check_u32("WAKE is wakeup", (uint32_t)q9k_sig_is_wakeup(Q9K_SIG_WAKE), Q9K_TRUE);
    check_u32("KILL is system", (uint32_t)q9k_sig_is_system(Q9K_SIG_KILL), Q9K_TRUE);
    check_u32("31 is system", (uint32_t)q9k_sig_is_system(31U), Q9K_TRUE);
    check_u32("32 is user", (uint32_t)q9k_sig_is_system(32U), Q9K_FALSE);
    check_u32("KILL not maskable", (uint32_t)q9k_sig_is_maskable(Q9K_SIG_KILL), Q9K_FALSE);
    check_u32("WAKE not maskable", (uint32_t)q9k_sig_is_maskable(Q9K_SIG_WAKE), Q9K_FALSE);
    check_u32("ABORT maskable", (uint32_t)q9k_sig_is_maskable(Q9K_SIG_ABORT), Q9K_TRUE);
    check_u32("user 256 maskable", (uint32_t)q9k_sig_is_maskable(256U), Q9K_TRUE);

    /* Q$SigMask level arithmetic. */
    check_u32("mask inc 0 -> 1", (uint32_t)q9k_sig_mask_step(0U, 1), 1U);
    check_u32("mask inc 0xFFFF saturates", (uint32_t)q9k_sig_mask_step(0xFFFFU, 1), 0xFFFFU);
    check_u32("mask dec 1 -> 0", (uint32_t)q9k_sig_mask_step(1U, -1), 0U);
    check_u32("mask dec 0 clamps", (uint32_t)q9k_sig_mask_step(0U, -1), 0U);
    check_u32("mask clear 5 -> 0", (uint32_t)q9k_sig_mask_step(5U, 0), 0U);
}

static void test_fifo_and_os9_policy(void)
{
    uint16_t buf[4];
    Q9K_SigQueue q;
    uint16_t s = 0U;

    q9k_sigq_init(&q, buf, 4U);
    check_u32("empty after init", (uint32_t)q9k_sigq_empty(&q), Q9K_TRUE);
    check_u32("not full after init", (uint32_t)q9k_sigq_full(&q), Q9K_FALSE);
    check_u32("count == 0", q9k_sigq_count(&q), 0U);

    /* OS-9 reserved-slot policy: capacity 4 allows 3 user signals, reserves 4th for system. */
    check_u32("push_os9 user 100", (uint32_t)q9k_sigq_push_os9(&q, 100U), Q9K_TRUE);
    check_u32("push_os9 user 101", (uint32_t)q9k_sigq_push_os9(&q, 101U), Q9K_TRUE);
    check_u32("push_os9 user 102", (uint32_t)q9k_sigq_push_os9(&q, 102U), Q9K_TRUE);
    check_u32("push_os9 4th user rejected", (uint32_t)q9k_sigq_push_os9(&q, 103U), Q9K_FALSE);
    check_u32("has_system false", (uint32_t)q9k_sigq_has_system(&q, &s), Q9K_FALSE);
    check_u32("push_os9 4th system accepted",
              (uint32_t)q9k_sigq_push_os9(&q, Q9K_SIG_INTERRUPT), Q9K_TRUE);
    check_u32("full after 4th", (uint32_t)q9k_sigq_full(&q), Q9K_TRUE);
    check_u32("has_system true", (uint32_t)q9k_sigq_has_system(&q, &s), Q9K_TRUE);
    check_u32("has_system code == INTERRUPT", (uint32_t)s, Q9K_SIG_INTERRUPT);
    check_u32("push when full fails", (uint32_t)q9k_sigq_push(&q, 200U), Q9K_FALSE);

    /* FIFO order and wrap-around. */
    check_u32("peek == 100", (uint32_t)q9k_sigq_peek(&q, &s), Q9K_TRUE);
    check_u32("peek val == 100", (uint32_t)s, 100U);
    check_u32("pop 100", (uint32_t)q9k_sigq_pop(&q, &s), Q9K_TRUE);
    check_u32("pop val 100", (uint32_t)s, 100U);
    check_u32("pop 101", (uint32_t)q9k_sigq_pop(&q, &s), Q9K_TRUE);
    check_u32("pop val 101", (uint32_t)s, 101U);

    /* Now head == 2, count == 2 (102, INTERRUPT); push 2 more wraps around end of buf[4]. */
    check_u32("push_os9 user 200 (system already pending)",
              (uint32_t)q9k_sigq_push_os9(&q, 200U), Q9K_TRUE);
    check_u32("push_os9 user 201 (4th slot ok because system pending)",
              (uint32_t)q9k_sigq_push_os9(&q, 201U), Q9K_TRUE);
    check_u32("pop 102", (uint32_t)q9k_sigq_pop(&q, &s) && s == 102U, 1U);
    check_u32("pop INTERRUPT", (uint32_t)q9k_sigq_pop(&q, &s) && s == Q9K_SIG_INTERRUPT, 1U);
    check_u32("pop wrapped 200", (uint32_t)q9k_sigq_pop(&q, &s) && s == 200U, 1U);
    check_u32("pop wrapped 201", (uint32_t)q9k_sigq_pop(&q, &s) && s == 201U, 1U);
    check_u32("empty after drain", (uint32_t)q9k_sigq_empty(&q), Q9K_TRUE);
    check_u32("pop empty fails", (uint32_t)q9k_sigq_pop(&q, &s), Q9K_FALSE);
}

static void test_mask_delivery_and_remove(void)
{
    uint16_t buf[4];
    Q9K_SigQueue q;
    uint16_t s = 0U;

    q9k_sigq_init(&q, buf, 4U);
    (void)q9k_sigq_push(&q, 50U);
    (void)q9k_sigq_push(&q, Q9K_SIG_KILL);
    (void)q9k_sigq_push(&q, 50U);
    (void)q9k_sigq_push(&q, 60U);

    /* While masked, only non-maskable KILL is deliverable (FIFO of others preserved). */
    check_u32("masked deliverable finds KILL",
              (uint32_t)q9k_sigq_pop_deliverable(&q, 1U, &s), Q9K_TRUE);
    check_u32("masked deliverable == KILL", (uint32_t)s, Q9K_SIG_KILL);
    check_u32("masked deliverable now none",
              (uint32_t)q9k_sigq_pop_deliverable(&q, 1U, &s), Q9K_FALSE);

    /* Remove matching signal 50 (two occurrences), leaving 60. */
    check_u32("remove_matching(50) == 2", q9k_sigq_remove_matching(&q, 50U), 2U);
    check_u32("count == 1 after remove", q9k_sigq_count(&q), 1U);
    check_u32("unmasked deliverable == 60",
              (uint32_t)q9k_sigq_pop_deliverable(&q, 0U, &s) && s == 60U, 1U);

    /* Clear, NULL and capacity-0 guards. */
    (void)q9k_sigq_push(&q, 77U);
    q9k_sigq_clear(&q);
    check_u32("empty after clear", (uint32_t)q9k_sigq_empty(&q), Q9K_TRUE);

    q9k_sigq_init(&q, buf, 0U);
    check_u32("cap 0 is full", (uint32_t)q9k_sigq_full(&q), Q9K_TRUE);
    check_u32("cap 0 push fails", (uint32_t)q9k_sigq_push(&q, 1U), Q9K_FALSE);
    check_u32("NULL queue empty", (uint32_t)q9k_sigq_empty(NULL), Q9K_TRUE);
    check_u32("NULL queue count 0", q9k_sigq_count(NULL), 0U);
    check_u32("NULL queue pop fails", (uint32_t)q9k_sigq_pop(NULL, &s), Q9K_FALSE);
}

int main(void)
{
    test_classification_and_mask();
    test_fifo_and_os9_policy();
    test_mask_delivery_and_remove();

    if (g_failures != 0) {
        printf("test_q9k_sig: %d FAILED (%d checks)\n", g_failures, g_checks);
        return 1;
    }
    printf("test_q9k_sig: %d checks OK\n", g_checks);
    return 0;
}
