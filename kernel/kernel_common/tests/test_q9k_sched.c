/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_sched.c
 *
 * Description:  Host unit tests for kernel_common/q9k_sched.{h,c}: OS-9 priority eligibility,
 *               aging step (uncapped, capped, high-priority exemption, saturation at 0xFFFF) and
 *               circular intrusive Q9K_QLink queue operations (init, empty, push_tail,
 *               insert_before, remove, FIFO order, NULL guards).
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

#include "q9k_sched.h"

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

static void test_policy(void)
{
    static const uint16_t cases[][5] = {
        /* priority, age, minimum, maximum, expected_age */
        { 100U, 100U,   0U,   0U, 101U },
        { 100U, 65535U, 0U,   0U, 65535U },
        {  99U,  99U, 100U,   0U,  99U },
        {  99U, 120U, 100U,   0U, 120U },
        { 100U,  99U, 100U,   0U,  99U },
        { 100U, 139U,   0U, 140U, 140U },
        { 100U, 140U,   0U, 140U, 140U },
        { 100U, 150U,   0U, 140U, 140U },
        { 140U, 140U,   0U, 140U, 140U },
        { 141U, 141U,   0U, 140U, 141U },
        { 200U, 250U,   0U, 140U, 200U },
        { 65535U, 65535U, 0U, 140U, 65535U },
        {   0U,   0U,   0U,   0U,   1U },
        { 100U, 100U, 100U,   0U, 101U }
    };
    size_t i;

    for (i = 0U; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        check_u32("age_step case",
                  (uint32_t)q9k_sched_age_step(cases[i][0], cases[i][1],
                                               cases[i][2], cases[i][3]),
                  (uint32_t)cases[i][4]);
    }

    check_u32("eligible pty < min", (uint32_t)q9k_sched_eligible(99U, 120U, 100U), Q9K_FALSE);
    check_u32("eligible age < min", (uint32_t)q9k_sched_eligible(120U, 99U, 100U), Q9K_FALSE);
    check_u32("eligible exact min", (uint32_t)q9k_sched_eligible(100U, 100U, 100U), Q9K_TRUE);
    check_u32("eligible min == 0", (uint32_t)q9k_sched_eligible(0U, 0U, 0U), Q9K_TRUE);

    /* Step-by-one capped aging (x86 semantics). */
    check_u32("age_capped 2 max 10 -> 3", (uint32_t)q9k_sched_age_capped(2U, 10U), 3U);
    check_u32("age_capped 9 max 10 -> 10", (uint32_t)q9k_sched_age_capped(9U, 10U), 10U);
    check_u32("age_capped 10 max 10 -> 10", (uint32_t)q9k_sched_age_capped(10U, 10U), 10U);
    check_u32("age_capped 20 max 10 -> 20", (uint32_t)q9k_sched_age_capped(20U, 10U), 20U);
    check_u32("age_capped 0 max 0 -> 1", (uint32_t)q9k_sched_age_capped(0U, 0U), 1U);
    check_u32("age_capped 65535 max 0 -> 65535",
              (uint32_t)q9k_sched_age_capped(65535U, 0U), 65535U);
}

typedef struct test_item {
    Q9K_QLink link;
    uint32_t id;
} TestItem;

static void test_qlink(void)
{
    Q9K_QLink head;
    TestItem a;
    TestItem b;
    TestItem c;

    a.id = 1U;
    b.id = 2U;
    c.id = 3U;

    q9k_qlink_init(&head);
    q9k_qlink_init(&a.link);
    q9k_qlink_init(&b.link);
    q9k_qlink_init(&c.link);

    check_u32("empty after init", (uint32_t)q9k_qlink_empty(&head), Q9K_TRUE);
    check_u32("NULL queue is empty", (uint32_t)q9k_qlink_empty(NULL), Q9K_TRUE);

    /* Push tail builds FIFO order: a, c. */
    q9k_qlink_push_tail(&head, &a.link);
    q9k_qlink_push_tail(&head, &c.link);
    check_u32("non-empty after push", (uint32_t)q9k_qlink_empty(&head), Q9K_FALSE);

    /* Insert b before c -> order: a, b, c. */
    q9k_qlink_insert_before(&c.link, &b.link);
    check_u32("first == a", ((TestItem *)head.next)->id, 1U);
    check_u32("second == b", ((TestItem *)head.next->next)->id, 2U);
    check_u32("third == c", ((TestItem *)head.next->next->next)->id, 3U);
    check_u32("wrap to head", (head.next->next->next->next == &head) ? 1U : 0U, 1U);
    check_u32("prev of head == c", ((TestItem *)head.prev)->id, 3U);

    /* Remove middle node b -> order: a, c; b points to itself. */
    q9k_qlink_remove(&b.link);
    check_u32("b unlinked", (uint32_t)q9k_qlink_empty(&b.link), Q9K_TRUE);
    check_u32("after remove b: first == a", ((TestItem *)head.next)->id, 1U);
    check_u32("after remove b: second == c", ((TestItem *)head.next->next)->id, 3U);
    check_u32("after remove b: prev of c == a", ((TestItem *)c.link.prev)->id, 1U);

    /* Remove remaining nodes -> empty again. */
    q9k_qlink_remove(&a.link);
    q9k_qlink_remove(&c.link);
    check_u32("empty after removing all", (uint32_t)q9k_qlink_empty(&head), Q9K_TRUE);

    /* NULL guards must be safe no-ops. */
    q9k_qlink_init(NULL);
    q9k_qlink_remove(NULL);
    q9k_qlink_insert_before(NULL, &a.link);
    q9k_qlink_insert_before(&head, NULL);
    q9k_qlink_push_tail(NULL, &a.link);
    check_u32("head still empty after NULL ops", (uint32_t)q9k_qlink_empty(&head), Q9K_TRUE);
}

int main(void)
{
    test_policy();
    test_qlink();

    if (g_failures != 0) {
        printf("test_q9k_sched: %d FAILED (%d checks)\n", g_failures, g_checks);
        return 1;
    }
    printf("test_q9k_sched: %d checks OK\n", g_checks);
    return 0;
}
