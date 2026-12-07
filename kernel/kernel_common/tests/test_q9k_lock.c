/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_lock.c
 *
 * Description:  Host unit tests for kernel_common/q9k_lock.{h,c}: initialization and NULL
 *               guards, pure owner transitions, waiter-priority ordering (highest first, FIFO
 *               for ties), uncontended and contended acquire/release, owner-checked release vs.
 *               unconditional handoff, self-acquire default vs. Q9K_LOCK_FLAG_NO_SELF, waiter
 *               removal (start/middle/end/not-present) for timeout/signal/exit cleanup, and
 *               Q$Ddlk waits-for cycle detection.
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Initial version (19th kernel_common test suite)                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include <stdio.h>

#include "q9k_lock.h"

static int g_failures = 0;
static int g_checks = 0;

/* Synthetic waits-for table used by test_deadlock_detection. */
typedef struct WaitsTable {
    uint32_t waits_for[8];
    uint8_t  valid[8];
} WaitsTable;

/*-------------------------------------------------------------------------------------------------
 * Function:     check_u32
 * Description:  Asserts that got equals want and updates check/failure totals.
 * Parameter:    const char *label                assertion description
 *               uint32_t got                     observed value
 *               uint32_t want                    expected value
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
static void check_u32(const char *label, uint32_t got, uint32_t want)
{
    ++g_checks;
    if (got != want) {
        printf("FAIL: %s (got 0x%08X / %u, want 0x%08X / %u)\n",
               label, (unsigned int)got, (unsigned int)got,
               (unsigned int)want, (unsigned int)want);
        ++g_failures;
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:     lookup_waits_for
 * Description:  Q9K_LockWaitsForFn callback backed by a synthetic WaitsTable.
 * Parameter:    uint32_t proc_id                 process ID (1..7 valid if valid[id] != 0)
 *               uint32_t *out_waits_for          output receiving the target ID
 *               void *ctx                        pointer to WaitsTable
 * Return:       int                              1 when valid, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int lookup_waits_for(uint32_t proc_id, uint32_t *out_waits_for, void *ctx)
{
    const WaitsTable *wt = (const WaitsTable *)ctx;

    if (proc_id == 0U || proc_id >= 8U || wt->valid[proc_id] == 0U) {
        return 0;
    }
    *out_waits_for = wt->waits_for[proc_id];
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_init_and_pure_helpers
 * Description:  Verifies NULL guards, pure owner-transition rules, and priority predicate.
 * Parameter:    void
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
static void test_init_and_pure_helpers(void)
{
    Q9K_Lock lock;
    Q9K_LockWaiter w;
    Q9K_LockWaiter *woken = &w;
    uint32_t owner = 0U;

    check_u32("init NULL lock -> PARAM", q9k_lock_init(NULL, 0U), Q9K_ERR_PARAM);
    check_u32("waiter init NULL -> PARAM", q9k_lock_waiter_init(NULL, 1U, 10U), Q9K_ERR_PARAM);
    check_u32("waiter init owner 0 -> PARAM", q9k_lock_waiter_init(&w, 0U, 10U), Q9K_ERR_PARAM);
    check_u32("try_acquire NULL -> PARAM", q9k_lock_try_acquire(NULL, 1U), Q9K_ERR_PARAM);
    check_u32("acquire_or_enqueue NULL -> PARAM",
              q9k_lock_acquire_or_enqueue(NULL, &w), Q9K_ERR_PARAM);
    check_u32("release NULL -> PARAM", q9k_lock_release(NULL, 1U, &woken), Q9K_ERR_PARAM);
    check_u32("release NULL clears out_woken", woken == NULL ? 1U : 0U, 1U);
    check_u32("handoff NULL -> PARAM", q9k_lock_handoff(NULL, &woken), Q9K_ERR_PARAM);
    check_u32("remove_waiter NULL -> FALSE",
              (uint32_t)q9k_lock_remove_waiter(NULL, &w), Q9K_FALSE);
    check_u32("is_held NULL -> FALSE", (uint32_t)q9k_lock_is_held(NULL), Q9K_FALSE);
    check_u32("owner NULL -> 0", q9k_lock_owner(NULL), 0U);
    check_u32("waiter_count NULL -> 0", q9k_lock_waiter_count(NULL), 0U);

    /* Pure owner helper. */
    check_u32("try_owner NULL -> PARAM", q9k_lock_try_owner(NULL, 5U), Q9K_ERR_PARAM);
    check_u32("try_owner caller 0 -> PARAM", q9k_lock_try_owner(&owner, 0U), Q9K_ERR_PARAM);
    check_u32("try_owner free -> OK", q9k_lock_try_owner(&owner, 5U), Q9K_ERR_OK);
    check_u32("try_owner sets 5", owner, 5U);
    check_u32("try_owner same owner -> OK", q9k_lock_try_owner(&owner, 5U), Q9K_ERR_OK);
    check_u32("try_owner other -> NOLOCK", q9k_lock_try_owner(&owner, 6U), Q9K_ERR_NOLOCK);
    check_u32("try_owner keeps 5", owner, 5U);

    /* Priority predicate: higher value precedes, equal does not (FIFO). */
    check_u32("prio 20 > 10 -> TRUE", (uint32_t)q9k_lock_waiter_precedes(20U, 10U), Q9K_TRUE);
    check_u32("prio 10 == 10 -> FALSE", (uint32_t)q9k_lock_waiter_precedes(10U, 10U), Q9K_FALSE);
    check_u32("prio 5 < 10 -> FALSE", (uint32_t)q9k_lock_waiter_precedes(5U, 10U), Q9K_FALSE);

    /* Valid init state. */
    check_u32("init lock OK", q9k_lock_init(&lock, Q9K_LOCK_FLAG_NONE), Q9K_ERR_OK);
    check_u32("fresh lock not held", (uint32_t)q9k_lock_is_held(&lock), Q9K_FALSE);
    check_u32("fresh lock owner 0", q9k_lock_owner(&lock), 0U);
    check_u32("fresh lock waiters 0", q9k_lock_waiter_count(&lock), 0U);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_priority_handoff_and_release
 * Description:  Verifies uncontended acquire, priority-ordered + FIFO-tie queuing, non-owner
 *               release rejection, sequential handoffs, and unconditional handoff.
 * Parameter:    void
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
static void test_priority_handoff_and_release(void)
{
    Q9K_Lock lock;
    Q9K_LockWaiter w_low;
    Q9K_LockWaiter w_mid1;
    Q9K_LockWaiter w_mid2;
    Q9K_LockWaiter w_high;
    Q9K_LockWaiter *woken = NULL;

    check_u32("init lock", q9k_lock_init(&lock, Q9K_LOCK_FLAG_NONE), Q9K_ERR_OK);
    check_u32("init w_low", q9k_lock_waiter_init(&w_low, 11U, 10U), Q9K_ERR_OK);
    check_u32("init w_mid1", q9k_lock_waiter_init(&w_mid1, 12U, 50U), Q9K_ERR_OK);
    check_u32("init w_mid2", q9k_lock_waiter_init(&w_mid2, 13U, 50U), Q9K_ERR_OK);
    check_u32("init w_high", q9k_lock_waiter_init(&w_high, 14U, 90U), Q9K_ERR_OK);

    /* Uncontended acquire by PID 10. */
    check_u32("try_acquire PID 10", q9k_lock_try_acquire(&lock, 10U), Q9K_ERR_OK);
    check_u32("lock held", (uint32_t)q9k_lock_is_held(&lock), Q9K_TRUE);
    check_u32("owner == 10", q9k_lock_owner(&lock), 10U);
    /* Default self-acquire is idempotent. */
    check_u32("self-acquire default -> OK", q9k_lock_try_acquire(&lock, 10U), Q9K_ERR_OK);
    /* Contended try_acquire fails without queuing. */
    check_u32("contended try_acquire -> NOLOCK", q9k_lock_try_acquire(&lock, 11U), Q9K_ERR_NOLOCK);

    /* Enqueue waiters in mixed priority order: 10, 50(12), 90(14), 50(13). */
    check_u32("enqueue w_low", q9k_lock_acquire_or_enqueue(&lock, &w_low), Q9K_ERR_NOLOCK);
    check_u32("enqueue w_mid1", q9k_lock_acquire_or_enqueue(&lock, &w_mid1), Q9K_ERR_NOLOCK);
    check_u32("enqueue w_high", q9k_lock_acquire_or_enqueue(&lock, &w_high), Q9K_ERR_NOLOCK);
    check_u32("enqueue w_mid2", q9k_lock_acquire_or_enqueue(&lock, &w_mid2), Q9K_ERR_NOLOCK);
    check_u32("waiter_count == 4", q9k_lock_waiter_count(&lock), 4U);

    /* Non-owner release must fail with NOLOCK and leave state unchanged. */
    check_u32("non-owner release -> NOLOCK", q9k_lock_release(&lock, 99U, &woken), Q9K_ERR_NOLOCK);
    check_u32("owner still 10", q9k_lock_owner(&lock), 10U);
    check_u32("waiter_count still 4", q9k_lock_waiter_count(&lock), 4U);

    /* Sequential releases must wake: 14 (prio 90) -> 12 (prio 50 first) -> 13 (prio 50 second) -> 11 (prio 10) -> free. */
    check_u32("release 10 -> wakes 14", q9k_lock_release(&lock, 10U, &woken), Q9K_ERR_OK);
    check_u32("woken == &w_high", woken == &w_high ? 1U : 0U, 1U);
    check_u32("owner == 14", q9k_lock_owner(&lock), 14U);
    check_u32("waiters == 3", q9k_lock_waiter_count(&lock), 3U);

    check_u32("release 14 -> wakes 12", q9k_lock_release(&lock, 14U, &woken), Q9K_ERR_OK);
    check_u32("woken == &w_mid1 (FIFO)", woken == &w_mid1 ? 1U : 0U, 1U);
    check_u32("owner == 12", q9k_lock_owner(&lock), 12U);

    /* Unconditional handoff (Q$Rellk system-state override) wakes 13. */
    check_u32("handoff -> wakes 13", q9k_lock_handoff(&lock, &woken), Q9K_ERR_OK);
    check_u32("woken == &w_mid2 (FIFO)", woken == &w_mid2 ? 1U : 0U, 1U);
    check_u32("owner == 13", q9k_lock_owner(&lock), 13U);

    check_u32("release 13 -> wakes 11", q9k_lock_release(&lock, 13U, &woken), Q9K_ERR_OK);
    check_u32("woken == &w_low", woken == &w_low ? 1U : 0U, 1U);
    check_u32("owner == 11", q9k_lock_owner(&lock), 11U);
    check_u32("waiters == 0", q9k_lock_waiter_count(&lock), 0U);

    check_u32("release 11 -> free", q9k_lock_release(&lock, 11U, &woken), Q9K_ERR_OK);
    check_u32("woken == NULL", woken == NULL ? 1U : 0U, 1U);
    check_u32("lock free", (uint32_t)q9k_lock_is_held(&lock), Q9K_FALSE);
    check_u32("release free lock -> NOLOCK", q9k_lock_release(&lock, 11U, &woken), Q9K_ERR_NOLOCK);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_no_self_and_remove_waiter
 * Description:  Verifies Q9K_LOCK_FLAG_NO_SELF self-deadlock rejection and waiter removal at
 *               start, middle, end, and not-present (process-exit / signal cleanup).
 * Parameter:    void
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
static void test_no_self_and_remove_waiter(void)
{
    Q9K_Lock lock;
    Q9K_LockWaiter w1;
    Q9K_LockWaiter w2;
    Q9K_LockWaiter w3;
    Q9K_LockWaiter w_other;
    Q9K_LockWaiter *woken = NULL;

    check_u32("init NO_SELF lock", q9k_lock_init(&lock, Q9K_LOCK_FLAG_NO_SELF), Q9K_ERR_OK);
    check_u32("init w1", q9k_lock_waiter_init(&w1, 21U, 30U), Q9K_ERR_OK);
    check_u32("init w2", q9k_lock_waiter_init(&w2, 22U, 20U), Q9K_ERR_OK);
    check_u32("init w3", q9k_lock_waiter_init(&w3, 23U, 10U), Q9K_ERR_OK);
    check_u32("init w_other", q9k_lock_waiter_init(&w_other, 24U, 15U), Q9K_ERR_OK);

    /* Acquire by PID 20, then self-acquire must return DEADLK. */
    check_u32("acquire 20", q9k_lock_try_acquire(&lock, 20U), Q9K_ERR_OK);
    check_u32("self try_acquire -> DEADLK", q9k_lock_try_acquire(&lock, 20U), Q9K_ERR_DEADLK);
    check_u32("init self waiter", q9k_lock_waiter_init(&w_other, 20U, 15U), Q9K_ERR_OK);
    check_u32("self acquire_or_enqueue -> DEADLK",
              q9k_lock_acquire_or_enqueue(&lock, &w_other), Q9K_ERR_DEADLK);
    check_u32("waiters still 0", q9k_lock_waiter_count(&lock), 0U);

    /* Queue w1 (30), w2 (20), w3 (10). */
    check_u32("queue w1", q9k_lock_acquire_or_enqueue(&lock, &w1), Q9K_ERR_NOLOCK);
    check_u32("queue w2", q9k_lock_acquire_or_enqueue(&lock, &w2), Q9K_ERR_NOLOCK);
    check_u32("queue w3", q9k_lock_acquire_or_enqueue(&lock, &w3), Q9K_ERR_NOLOCK);
    check_u32("waiters == 3", q9k_lock_waiter_count(&lock), 3U);

    /* Remove not-present waiter -> FALSE. */
    check_u32("remove unqueued -> FALSE",
              (uint32_t)q9k_lock_remove_waiter(&lock, &w_other), Q9K_FALSE);
    check_u32("waiters still 3", q9k_lock_waiter_count(&lock), 3U);

    /* Remove middle (w2), then start (w1), then end (w3). */
    check_u32("remove middle w2 -> TRUE", (uint32_t)q9k_lock_remove_waiter(&lock, &w2), Q9K_TRUE);
    check_u32("remove w2 again -> FALSE", (uint32_t)q9k_lock_remove_waiter(&lock, &w2), Q9K_FALSE);
    check_u32("waiters == 2", q9k_lock_waiter_count(&lock), 2U);

    check_u32("remove start w1 -> TRUE", (uint32_t)q9k_lock_remove_waiter(&lock, &w1), Q9K_TRUE);
    check_u32("waiters == 1", q9k_lock_waiter_count(&lock), 1U);

    /* Release hands off to remaining w3. */
    check_u32("release 20 -> wakes w3", q9k_lock_release(&lock, 20U, &woken), Q9K_ERR_OK);
    check_u32("woken == &w3", woken == &w3 ? 1U : 0U, 1U);
    check_u32("owner == 23", q9k_lock_owner(&lock), 23U);
    check_u32("waiters == 0", q9k_lock_waiter_count(&lock), 0U);

    /* Re-queue w1 and remove as end/only element. */
    check_u32("re-queue w1", q9k_lock_acquire_or_enqueue(&lock, &w1), Q9K_ERR_NOLOCK);
    check_u32("remove end w1 -> TRUE", (uint32_t)q9k_lock_remove_waiter(&lock, &w1), Q9K_TRUE);
    check_u32("waiters == 0 after end remove", q9k_lock_waiter_count(&lock), 0U);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_deadlock_detection
 * Description:  Verifies Q$Ddlk waits-for cycle detection (clear, acyclic, 2-cycle, 3-cycle,
 *               unknown PID, max_steps bound, and invalid arguments).
 * Parameter:    void
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
static void test_deadlock_detection(void)
{
    WaitsTable wt;
    uint32_t i;

    for (i = 0U; i < 8U; ++i) {
        wt.waits_for[i] = 0U;
        wt.valid[i] = 0U;
    }
    wt.valid[1] = 1U;
    wt.valid[2] = 1U;
    wt.valid[3] = 1U;

    /* Clear (target == 0) always succeeds. */
    check_u32("ddlk clear -> OK",
              q9k_lock_check_deadlock(1U, 0U, 8U, lookup_waits_for, &wt), Q9K_ERR_OK);
    /* Invalid args. */
    check_u32("ddlk caller 0 -> PARAM",
              q9k_lock_check_deadlock(0U, 2U, 8U, lookup_waits_for, &wt), Q9K_ERR_PARAM);
    check_u32("ddlk NULL lookup -> PARAM",
              q9k_lock_check_deadlock(1U, 2U, 8U, NULL, &wt), Q9K_ERR_PARAM);
    /* Unknown process. */
    check_u32("ddlk unknown target -> IPRCID",
              q9k_lock_check_deadlock(1U, 7U, 8U, lookup_waits_for, &wt), Q9K_ERR_IPRCID);

    /* Acyclic chain: 2 -> 3 -> 0; 1 waiting for 2 is safe. */
    wt.waits_for[2] = 3U;
    wt.waits_for[3] = 0U;
    check_u32("ddlk acyclic 1->2->3 -> OK",
              q9k_lock_check_deadlock(1U, 2U, 8U, lookup_waits_for, &wt), Q9K_ERR_OK);

    /* 3-node cycle: 2 -> 3 -> 1; 1 waiting for 2 closes cycle -> DEADLK. */
    wt.waits_for[3] = 1U;
    check_u32("ddlk 3-cycle 1->2->3->1 -> DEADLK",
              q9k_lock_check_deadlock(1U, 2U, 8U, lookup_waits_for, &wt), Q9K_ERR_DEADLK);

    /* 2-node cycle: 2 -> 1; 1 waiting for 2 -> DEADLK. */
    wt.waits_for[2] = 1U;
    check_u32("ddlk 2-cycle 1->2->1 -> DEADLK",
              q9k_lock_check_deadlock(1U, 2U, 8U, lookup_waits_for, &wt), Q9K_ERR_DEADLK);

    /* Cycle not involving caller (2 -> 3 -> 2) hits max_steps -> DEADLK. */
    wt.waits_for[2] = 3U;
    wt.waits_for[3] = 2U;
    check_u32("ddlk detached cycle hits max_steps -> DEADLK",
              q9k_lock_check_deadlock(1U, 2U, 4U, lookup_waits_for, &wt), Q9K_ERR_DEADLK);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     main
 * Description:  Runs all q9k_lock host unit tests and reports check/failure totals.
 * Parameter:    void
 * Return:       int                              0 when all checks pass, 1 otherwise
 *-------------------------------------------------------------------------------------------------*/
int main(void)
{
    test_init_and_pure_helpers();
    test_priority_handoff_and_release();
    test_no_self_and_remove_waiter();
    test_deadlock_detection();
    printf("test_q9k_lock: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
