/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_irqtab.c
 *
 * Description:  Host unit tests for kernel_common/q9k_irqtab.{h,c}: table initialization,
 *               priority-sorted insertion (ascending, descending, equal-priority FIFO stability),
 *               exclusive priority-0 and single priority-1 conflict enforcement, capacity limits,
 *               compact removal (start/middle/end/not-found/service+data match), multi-vector
 *               isolation, claim-on-first-match vs. unclaimed dispatch, and NULL/bounds checks.
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Initial version (18th kernel_common test suite)                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include <stdio.h>

#include "q9k_irqtab.h"

static int g_failures = 0;
static int g_checks = 0;

/* Dispatch recorder used by test_dispatch. */
typedef struct DispatchLog {
    uintptr_t order[8];
    uint32_t  count;
    uintptr_t claim_data;
} DispatchLog;

/*-------------------------------------------------------------------------------------------------
 * Function:     check_u32
 * Description:  Asserts that got equals want and records pass/fail counts.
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
 * Function:     make_entry
 * Description:  Constructs a Q9K_IrqEntry test record.
 * Parameter:    uint32_t vector                  interrupt vector number
 *               uint16_t priority                polling priority
 *               uintptr_t service                handler handle
 *               uintptr_t data                   driver context handle
 *               uintptr_t port                   optional port handle
 *               uint16_t flags                   optional flags
 * Return:       Q9K_IrqEntry                     populated entry struct
 *-------------------------------------------------------------------------------------------------*/
static Q9K_IrqEntry make_entry(uint32_t vector, uint16_t priority,
                               uintptr_t service, uintptr_t data,
                               uintptr_t port, uint16_t flags)
{
    Q9K_IrqEntry e;

    e.vector = vector;
    e.priority = priority;
    e.flags = flags;
    e.service = service;
    e.data = data;
    e.port = port;
    return e;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     record_dispatch
 * Description:  Test dispatch callback that records each invoked entry's data handle and claims
 *               the interrupt when entry->data matches log->claim_data.
 * Parameter:    const Q9K_IrqEntry *entry        dispatched entry
 *               void *ctx                        pointer to DispatchLog
 * Return:       int                              1 if claimed, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int record_dispatch(const Q9K_IrqEntry *entry, void *ctx)
{
    DispatchLog *log = (DispatchLog *)ctx;

    if (log->count < 8U) {
        log->order[log->count] = entry->data;
        log->count += 1U;
    }
    if (log->claim_data != (uintptr_t)0U && entry->data == log->claim_data) {
        return 1;
    }
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_init_and_null_guards
 * Description:  Verifies initialization validation, zero-capacity behavior, and NULL safety.
 * Parameter:    void
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
static void test_init_and_null_guards(void)
{
    Q9K_IrqEntry slots[4];
    Q9K_IrqTable tab;
    Q9K_IrqEntry e;
    DispatchLog log;

    e = make_entry(32U, 10U, (uintptr_t)0x1000U, (uintptr_t)0x2000U, (uintptr_t)0x3F8U, 1U);
    log.count = 0U;
    log.claim_data = (uintptr_t)0U;

    check_u32("init NULL tab", q9k_irqtab_init(NULL, slots, 4U), Q9K_ERR_PARAM);
    check_u32("init NULL entries with cap > 0", q9k_irqtab_init(&tab, NULL, 4U), Q9K_ERR_PARAM);
    check_u32("init cap == 0 allowed", q9k_irqtab_init(&tab, NULL, 0U), Q9K_ERR_OK);
    check_u32("add into cap == 0 -> MEMFUL", q9k_irqtab_add(&tab, &e), Q9K_ERR_MEMFUL);

    check_u32("init valid", q9k_irqtab_init(&tab, slots, 4U), Q9K_ERR_OK);
    check_u32("add NULL tab -> PARAM", q9k_irqtab_add(NULL, &e), Q9K_ERR_PARAM);
    check_u32("add NULL entry -> PARAM", q9k_irqtab_add(&tab, NULL), Q9K_ERR_PARAM);

    e.service = (uintptr_t)0U;
    check_u32("add zero service -> PARAM", q9k_irqtab_add(&tab, &e), Q9K_ERR_PARAM);

    check_u32("remove NULL tab -> PARAM",
              q9k_irqtab_remove(NULL, 32U, (uintptr_t)0U, (uintptr_t)0x2000U), Q9K_ERR_PARAM);
    check_u32("count NULL tab -> 0", q9k_irqtab_count(NULL, 32U), 0U);
    check_u32("find NULL tab -> NULL", q9k_irqtab_find(NULL, 32U, 0U) == NULL ? 1U : 0U, 1U);
    check_u32("dispatch NULL tab -> NONE",
              (uint32_t)q9k_irqtab_dispatch(NULL, 32U, record_dispatch, &log), Q9K_IRQ_NONE);
    check_u32("dispatch NULL fn -> NONE",
              (uint32_t)q9k_irqtab_dispatch(&tab, 32U, NULL, &log), Q9K_IRQ_NONE);
    check_u32("dispatch empty table -> NONE",
              (uint32_t)q9k_irqtab_dispatch(&tab, 32U, record_dispatch, &log), Q9K_IRQ_NONE);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_priority_order_and_stability
 * Description:  Verifies ascending/descending insertion, stable FIFO order for equal priorities,
 *               exclusive priority-0 / single priority-1 rules, and table-full handling.
 * Parameter:    void
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
static void test_priority_order_and_stability(void)
{
    Q9K_IrqEntry slots[6];
    Q9K_IrqTable tab;
    Q9K_IrqEntry e;
    const Q9K_IrqEntry *found;

    check_u32("init prio table", q9k_irqtab_init(&tab, slots, 6U), Q9K_ERR_OK);

    /* Insert priorities out of order: 50, 10, 30, 10 (second), 1, LAST. */
    e = make_entry(36U, 50U, (uintptr_t)0x101U, (uintptr_t)0xA1U, (uintptr_t)0x3F8U, 1U);
    check_u32("add prio 50", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);

    e = make_entry(36U, 10U, (uintptr_t)0x102U, (uintptr_t)0xA2U, (uintptr_t)0x2F8U, 2U);
    check_u32("add prio 10 first", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);

    e = make_entry(36U, 30U, (uintptr_t)0x103U, (uintptr_t)0xA3U, (uintptr_t)0x3E8U, 3U);
    check_u32("add prio 30", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);

    e = make_entry(36U, 10U, (uintptr_t)0x104U, (uintptr_t)0xA4U, (uintptr_t)0x2E8U, 4U);
    check_u32("add prio 10 second", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);

    e = make_entry(36U, Q9K_IRQ_PRIO_HIGH, (uintptr_t)0x105U, (uintptr_t)0xA5U, (uintptr_t)0U, 0U);
    check_u32("add prio 1", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);

    /* Conflict checks: second prio 1 and exclusive prio 0 must both be refused. */
    e = make_entry(36U, Q9K_IRQ_PRIO_HIGH, (uintptr_t)0x199U, (uintptr_t)0xA9U, (uintptr_t)0U, 0U);
    check_u32("duplicate prio 1 -> VCTBSY", q9k_irqtab_add(&tab, &e), Q9K_ERR_VCTBSY);

    e = make_entry(36U, Q9K_IRQ_PRIO_EXCLUSIVE, (uintptr_t)0x198U, (uintptr_t)0xA8U, (uintptr_t)0U, 0U);
    check_u32("prio 0 on busy vec -> VCTBSY", q9k_irqtab_add(&tab, &e), Q9K_ERR_VCTBSY);

    /* Add LAST sentinel priority to fill capacity (6/6). */
    e = make_entry(36U, Q9K_IRQ_PRIO_LAST, (uintptr_t)0x106U, (uintptr_t)0xA6U, (uintptr_t)0U, 0U);
    check_u32("add prio LAST", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);

    /* Table full (6/6). */
    e = make_entry(40U, 5U, (uintptr_t)0x107U, (uintptr_t)0xA7U, (uintptr_t)0U, 0U);
    check_u32("add full table -> MEMFUL", q9k_irqtab_add(&tab, &e), Q9K_ERR_MEMFUL);

    /* Verify exact sorted + stable order: 1(A5), 10(A2), 10(A4), 30(A3), 50(A1), LAST(A6). */
    check_u32("count vec 36 == 6", q9k_irqtab_count(&tab, 36U), 6U);
    found = q9k_irqtab_find(&tab, 36U, 0U);
    check_u32("idx 0 data == A5", found != NULL ? (uint32_t)found->data : 0U, 0xA5U);
    found = q9k_irqtab_find(&tab, 36U, 1U);
    check_u32("idx 1 data == A2 (stable first)", found != NULL ? (uint32_t)found->data : 0U, 0xA2U);
    found = q9k_irqtab_find(&tab, 36U, 2U);
    check_u32("idx 2 data == A4 (stable second)", found != NULL ? (uint32_t)found->data : 0U, 0xA4U);
    found = q9k_irqtab_find(&tab, 36U, 3U);
    check_u32("idx 3 data == A3", found != NULL ? (uint32_t)found->data : 0U, 0xA3U);
    found = q9k_irqtab_find(&tab, 36U, 4U);
    check_u32("idx 4 data == A1", found != NULL ? (uint32_t)found->data : 0U, 0xA1U);
    found = q9k_irqtab_find(&tab, 36U, 5U);
    check_u32("idx 5 data == A6", found != NULL ? (uint32_t)found->data : 0U, 0xA6U);
    check_u32("idx 6 out of range -> NULL", q9k_irqtab_find(&tab, 36U, 6U) == NULL ? 1U : 0U, 1U);

    /* Test exclusive priority 0 on a fresh table. */
    check_u32("re-init for exclusive", q9k_irqtab_init(&tab, slots, 6U), Q9K_ERR_OK);
    e = make_entry(32U, Q9K_IRQ_PRIO_EXCLUSIVE, (uintptr_t)0x200U, (uintptr_t)0xB0U, (uintptr_t)0U, 0U);
    check_u32("add exclusive prio 0", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);
    e = make_entry(32U, 10U, (uintptr_t)0x201U, (uintptr_t)0xB1U, (uintptr_t)0U, 0U);
    check_u32("add after prio 0 -> VCTBSY", q9k_irqtab_add(&tab, &e), Q9K_ERR_VCTBSY);
    /* Another vector is unaffected by exclusive vec 32. */
    e = make_entry(33U, 10U, (uintptr_t)0x202U, (uintptr_t)0xB2U, (uintptr_t)0U, 0U);
    check_u32("add on other vec 33 -> OK", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_remove_and_multivector
 * Description:  Verifies removal at start, middle, end, not-found, service-filtered removal,
 *               and multi-vector isolation.
 * Parameter:    void
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
static void test_remove_and_multivector(void)
{
    Q9K_IrqEntry slots[8];
    Q9K_IrqTable tab;
    Q9K_IrqEntry e;
    const Q9K_IrqEntry *found;

    check_u32("init remove table", q9k_irqtab_init(&tab, slots, 8U), Q9K_ERR_OK);

    /* Install handlers across vectors 10, 20, 30. */
    e = make_entry(20U, 5U, (uintptr_t)0x10U, (uintptr_t)0x100U, (uintptr_t)0U, 0U);
    check_u32("add v20 p5", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);
    e = make_entry(20U, 15U, (uintptr_t)0x20U, (uintptr_t)0x200U, (uintptr_t)0U, 0U);
    check_u32("add v20 p15", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);
    e = make_entry(20U, 25U, (uintptr_t)0x30U, (uintptr_t)0x300U, (uintptr_t)0U, 0U);
    check_u32("add v20 p25", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);
    e = make_entry(10U, 5U, (uintptr_t)0x40U, (uintptr_t)0x400U, (uintptr_t)0U, 0U);
    check_u32("add v10 p5", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);
    e = make_entry(30U, 5U, (uintptr_t)0x50U, (uintptr_t)0x500U, (uintptr_t)0U, 0U);
    check_u32("add v30 p5", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);

    /* Remove middle of vec 20 with wrong service -> PARAM. */
    check_u32("remove wrong service -> PARAM",
              q9k_irqtab_remove(&tab, 20U, (uintptr_t)0x99U, (uintptr_t)0x200U), Q9K_ERR_PARAM);
    /* Remove middle of vec 20 with exact service + data -> OK. */
    check_u32("remove middle v20",
              q9k_irqtab_remove(&tab, 20U, (uintptr_t)0x20U, (uintptr_t)0x200U), Q9K_ERR_OK);
    check_u32("v20 count == 2", q9k_irqtab_count(&tab, 20U), 2U);

    /* Remove first element in table (v10) via service=0 (data-only match). */
    check_u32("remove start v10",
              q9k_irqtab_remove(&tab, 10U, (uintptr_t)0U, (uintptr_t)0x400U), Q9K_ERR_OK);
    check_u32("v10 count == 0", q9k_irqtab_count(&tab, 10U), 0U);

    /* Remove last element in table (v30). */
    check_u32("remove end v30",
              q9k_irqtab_remove(&tab, 30U, (uintptr_t)0U, (uintptr_t)0x500U), Q9K_ERR_OK);
    check_u32("v30 count == 0", q9k_irqtab_count(&tab, 30U), 0U);

    /* Not found returns PARAM. */
    check_u32("remove missing -> PARAM",
              q9k_irqtab_remove(&tab, 20U, (uintptr_t)0U, (uintptr_t)0x999U), Q9K_ERR_PARAM);

    /* Remaining v20 entries keep their order: 0x100, 0x300. */
    found = q9k_irqtab_find(&tab, 20U, 0U);
    check_u32("v20[0] == 0x100", found != NULL ? (uint32_t)found->data : 0U, 0x100U);
    found = q9k_irqtab_find(&tab, 20U, 1U);
    check_u32("v20[1] == 0x300", found != NULL ? (uint32_t)found->data : 0U, 0x300U);
    check_u32("total count == 2", tab.count, 2U);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_dispatch
 * Description:  Verifies claim-on-first-match stop semantics, full traversal on unclaimed
 *               interrupts, and NONE on unregistered vectors.
 * Parameter:    void
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
static void test_dispatch(void)
{
    Q9K_IrqEntry slots[6];
    Q9K_IrqTable tab;
    Q9K_IrqEntry e;
    DispatchLog log;

    check_u32("init dispatch table", q9k_irqtab_init(&tab, slots, 6U), Q9K_ERR_OK);

    e = make_entry(44U, 20U, (uintptr_t)0x1000U, (uintptr_t)2U, (uintptr_t)0U, 0U);
    check_u32("add d2", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);
    e = make_entry(44U, 10U, (uintptr_t)0x1001U, (uintptr_t)1U, (uintptr_t)0U, 0U);
    check_u32("add d1", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);
    e = make_entry(44U, 30U, (uintptr_t)0x1002U, (uintptr_t)3U, (uintptr_t)0U, 0U);
    check_u32("add d3", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);
    e = make_entry(45U, 10U, (uintptr_t)0x1003U, (uintptr_t)9U, (uintptr_t)0U, 0U);
    check_u32("add other vec 45", q9k_irqtab_add(&tab, &e), Q9K_ERR_OK);

    /* Case 1: second handler (data == 2) claims -> stops before handler 3. */
    log.count = 0U;
    log.claim_data = (uintptr_t)2U;
    check_u32("dispatch claimed -> HANDLED",
              (uint32_t)q9k_irqtab_dispatch(&tab, 44U, record_dispatch, &log), Q9K_IRQ_HANDLED);
    check_u32("claimed call count == 2", log.count, 2U);
    check_u32("claimed call[0] == 1", (uint32_t)log.order[0], 1U);
    check_u32("claimed call[1] == 2", (uint32_t)log.order[1], 2U);

    /* Case 2: nobody claims -> calls all 3 on vec 44 (never vec 45) and returns UNCLAIMED. */
    log.count = 0U;
    log.claim_data = (uintptr_t)0U;
    check_u32("dispatch unclaimed -> UNCLAIMED",
              (uint32_t)q9k_irqtab_dispatch(&tab, 44U, record_dispatch, &log), Q9K_IRQ_UNCLAIMED);
    check_u32("unclaimed call count == 3", log.count, 3U);
    check_u32("unclaimed call[0] == 1", (uint32_t)log.order[0], 1U);
    check_u32("unclaimed call[1] == 2", (uint32_t)log.order[1], 2U);
    check_u32("unclaimed call[2] == 3", (uint32_t)log.order[2], 3U);

    /* Case 3: unregistered vector returns NONE without calling fn. */
    log.count = 0U;
    check_u32("dispatch vec 99 -> NONE",
              (uint32_t)q9k_irqtab_dispatch(&tab, 99U, record_dispatch, &log), Q9K_IRQ_NONE);
    check_u32("vec 99 call count == 0", log.count, 0U);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     main
 * Description:  Runs all q9k_irqtab host unit tests and reports check/failure totals.
 * Parameter:    void
 * Return:       int                              0 when all checks pass, 1 otherwise
 *-------------------------------------------------------------------------------------------------*/
int main(void)
{
    test_init_and_null_guards();
    test_priority_order_and_stability();
    test_remove_and_multivector();
    test_dispatch();
    printf("test_q9k_irqtab: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
