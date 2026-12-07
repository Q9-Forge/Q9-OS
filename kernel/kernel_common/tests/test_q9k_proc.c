/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_proc.c
 *
 * Description:  Host unit tests for kernel_common/q9k_proc.{h,c}: wrap-safe 16-bit PID
 *               allocation (normal, 0xFFFF -> 1 wrap without 0, skipping occupied PIDs, clean
 *               exhaustion), PID validation, process state predicates and names, parent/child
 *               wait matching, owner/superuser privilege checks, fault exit status, per-process
 *               memory block tracking, and NULL guards.
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Initial version (20th kernel_common test suite)                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include <stdio.h>
#include <string.h>

#include "q9k_proc.h"

static int g_failures = 0;
static int g_checks = 0;

/* Small occupancy set for PID allocation tests. */
typedef struct PidSet {
    uint16_t busy[8];
    uint32_t count;
    int      all_busy;
} PidSet;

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
 * Function:     check_str
 * Description:  Asserts that string got equals want.
 * Parameter:    const char *label                assertion description
 *               const char *got                  observed string
 *               const char *want                 expected string
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
static void check_str(const char *label, const char *got, const char *want)
{
    ++g_checks;
    if (got == NULL || strcmp(got, want) != 0) {
        printf("FAIL: %s (got '%s', want '%s')\n",
               label, got != NULL ? got : "(null)", want);
        ++g_failures;
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:     pid_set_in_use
 * Description:  Q9K_PidInUseFn callback backed by a small PidSet.
 * Parameter:    uint16_t pid                     candidate PID
 *               void *ctx                        pointer to PidSet
 * Return:       int                              1 if pid is marked busy, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int pid_set_in_use(uint16_t pid, void *ctx)
{
    const PidSet *set = (const PidSet *)ctx;
    uint32_t i;

    if (set->all_busy) {
        return 1;
    }
    for (i = 0U; i < set->count; ++i) {
        if (set->busy[i] == pid) {
            return 1;
        }
    }
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_pid_alloc
 * Description:  Verifies PID allocator init guards, sequential allocation, 0xFFFF -> 1 wrap
 *               without 0, skipping occupied PIDs, and clean exhaustion.
 * Parameter:    void
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
static void test_pid_alloc(void)
{
    Q9K_PidAlloc alloc;
    PidSet set;

    set.count = 0U;
    set.all_busy = 0;

    /* Invalid init parameters and NULL guards. */
    check_u32("init NULL alloc -> PARAM",
              q9k_pid_alloc_init(NULL, Q9K_PID_MIN, Q9K_PID_MAX), Q9K_ERR_PARAM);
    check_u32("init min_pid 0 -> PARAM",
              q9k_pid_alloc_init(&alloc, 0U, 10U), Q9K_ERR_PARAM);
    check_u32("init max < min -> PARAM",
              q9k_pid_alloc_init(&alloc, 10U, 5U), Q9K_ERR_PARAM);
    check_u32("next_pid NULL -> NONE",
              q9k_proc_next_pid(NULL, NULL, NULL), Q9K_PID_NONE);

    /* Wrap-around across 0xFFFF -> 1 (must never return 0). */
    check_u32("init full 16-bit range",
              q9k_pid_alloc_init(&alloc, Q9K_PID_MIN, Q9K_PID_MAX), Q9K_ERR_OK);
    alloc.next_pid = 0xFFFEU;
    check_u32("alloc 0xFFFE", q9k_proc_next_pid(&alloc, NULL, NULL), 0xFFFEU);
    check_u32("alloc 0xFFFF", q9k_proc_next_pid(&alloc, NULL, NULL), 0xFFFFU);
    check_u32("wrap -> 1 (never 0)", q9k_proc_next_pid(&alloc, NULL, NULL), 1U);
    check_u32("after wrap -> 2", q9k_proc_next_pid(&alloc, NULL, NULL), 2U);

    /* Skip occupied PIDs in a small range [1, 4]. */
    check_u32("init small range [1,4]", q9k_pid_alloc_init(&alloc, 1U, 4U), Q9K_ERR_OK);
    set.busy[0] = 1U;
    set.busy[1] = 3U;
    set.count = 2U;
    check_u32("skip 1 -> 2", q9k_proc_next_pid(&alloc, pid_set_in_use, &set), 2U);
    check_u32("skip 3 -> 4", q9k_proc_next_pid(&alloc, pid_set_in_use, &set), 4U);
    check_u32("wrap skip 1 -> 2", q9k_proc_next_pid(&alloc, pid_set_in_use, &set), 2U);

    /* Complete exhaustion returns Q9K_PID_NONE without hanging. */
    set.all_busy = 1;
    check_u32("all busy -> NONE",
              q9k_proc_next_pid(&alloc, pid_set_in_use, &set), Q9K_PID_NONE);

    /* PID validity helper. */
    check_u32("pid 0 invalid", (uint32_t)q9k_proc_pid_valid(0U, 48U), Q9K_FALSE);
    check_u32("pid 1 valid", (uint32_t)q9k_proc_pid_valid(1U, 48U), Q9K_TRUE);
    check_u32("pid 48 valid", (uint32_t)q9k_proc_pid_valid(48U, 48U), Q9K_TRUE);
    check_u32("pid 49 invalid", (uint32_t)q9k_proc_pid_valid(49U, 48U), Q9K_FALSE);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_states_and_relations
 * Description:  Verifies state predicates, state names, parent/child wait matching,
 *               owner/superuser privilege rules, and fault exit status encoding.
 * Parameter:    void
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
static void test_states_and_relations(void)
{
    /* Live vs. non-live states. */
    check_u32("FREE not live", (uint32_t)q9k_proc_is_live(Q9K_PROC_FREE), Q9K_FALSE);
    check_u32("ACTIVE live", (uint32_t)q9k_proc_is_live(Q9K_PROC_ACTIVE), Q9K_TRUE);
    check_u32("RUNNING live", (uint32_t)q9k_proc_is_live(Q9K_PROC_RUNNING), Q9K_TRUE);
    check_u32("SLEEPING live", (uint32_t)q9k_proc_is_live(Q9K_PROC_SLEEPING), Q9K_TRUE);
    check_u32("WAITING live", (uint32_t)q9k_proc_is_live(Q9K_PROC_WAITING), Q9K_TRUE);
    check_u32("DEAD not live", (uint32_t)q9k_proc_is_live(Q9K_PROC_DEAD), Q9K_FALSE);
    check_u32("ZOMBIE not live", (uint32_t)q9k_proc_is_live(Q9K_PROC_ZOMBIE), Q9K_FALSE);
    check_u32("SUSPENDED live", (uint32_t)q9k_proc_is_live(Q9K_PROC_SUSPENDED), Q9K_TRUE);
    check_u32("DEBUG live", (uint32_t)q9k_proc_is_live(Q9K_PROC_DEBUG), Q9K_TRUE);
    check_u32("ALLOCATED not live", (uint32_t)q9k_proc_is_live(Q9K_PROC_ALLOCATED), Q9K_FALSE);

    /* Collectable child states (Q$Wait). */
    check_u32("ZOMBIE can_wait", (uint32_t)q9k_proc_can_wait(Q9K_PROC_ZOMBIE), Q9K_TRUE);
    check_u32("DEAD can_wait", (uint32_t)q9k_proc_can_wait(Q9K_PROC_DEAD), Q9K_TRUE);
    check_u32("RUNNING !can_wait", (uint32_t)q9k_proc_can_wait(Q9K_PROC_RUNNING), Q9K_FALSE);
    check_u32("FREE !can_wait", (uint32_t)q9k_proc_can_wait(Q9K_PROC_FREE), Q9K_FALSE);

    /* State names. */
    check_str("name FREE", q9k_proc_state_name(Q9K_PROC_FREE), "free");
    check_str("name RUNNING", q9k_proc_state_name(Q9K_PROC_RUNNING), "running");
    check_str("name ZOMBIE", q9k_proc_state_name(Q9K_PROC_ZOMBIE), "zombie");
    check_str("name DEBUG", q9k_proc_state_name(Q9K_PROC_DEBUG), "debug");
    check_str("name unknown", q9k_proc_state_name(99U), "unknown");

    /* Parent/child matching. */
    check_u32("child match any",
              (uint32_t)q9k_proc_is_child_match(2U, 2U, 5U, 0U), Q9K_TRUE);
    check_u32("child match specific",
              (uint32_t)q9k_proc_is_child_match(2U, 2U, 5U, 5U), Q9K_TRUE);
    check_u32("child mismatch specific",
              (uint32_t)q9k_proc_is_child_match(2U, 2U, 5U, 6U), Q9K_FALSE);
    check_u32("child wrong parent",
              (uint32_t)q9k_proc_is_child_match(2U, 3U, 5U, 0U), Q9K_FALSE);
    check_u32("child parent 0 invalid",
              (uint32_t)q9k_proc_is_child_match(0U, 0U, 5U, 0U), Q9K_FALSE);

    /* Owner / superuser privilege checks (low 16 bits == 0 is superuser). */
    check_u32("owner 0.0 is superuser",
              (uint32_t)q9k_proc_is_superuser(0x00000000U), Q9K_TRUE);
    check_u32("owner 5.0 is superuser",
              (uint32_t)q9k_proc_is_superuser(0x00050000U), Q9K_TRUE);
    check_u32("owner 0.1 not superuser",
              (uint32_t)q9k_proc_is_superuser(0x00000001U), Q9K_FALSE);
    check_u32("superuser controls any",
              (uint32_t)q9k_proc_can_control(0x00000000U, 0x00020007U), Q9K_TRUE);
    check_u32("same owner controls self",
              (uint32_t)q9k_proc_can_control(0x00020007U, 0x00020007U), Q9K_TRUE);
    check_u32("different user denied",
              (uint32_t)q9k_proc_can_control(0x00020007U, 0x00020008U), Q9K_FALSE);

    /* Exit trap status. */
    check_u32("trap 6 -> 262", q9k_proc_exit_trap_status(6U), 262U);
    check_u32("trap 13 -> 269", q9k_proc_exit_trap_status(13U), 269U);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_mem_blocks
 * Description:  Verifies per-process system memory block tracking (add, full, exact remove,
 *               mismatch rejection, and slot reuse).
 * Parameter:    void
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
static void test_mem_blocks(void)
{
    Q9K_ProcMemBlock blocks[2];
    int a = 1;
    int b = 2;
    int c = 3;

    blocks[0].address = NULL;
    blocks[0].size = 0U;
    blocks[1].address = NULL;
    blocks[1].size = 0U;

    check_u32("mem_add NULL blocks -> PARAM",
              q9k_proc_mem_add(NULL, 2U, &a, 64U), Q9K_ERR_PARAM);
    check_u32("mem_add NULL addr -> PARAM",
              q9k_proc_mem_add(blocks, 2U, NULL, 64U), Q9K_ERR_PARAM);
    check_u32("mem_add block a", q9k_proc_mem_add(blocks, 2U, &a, 64U), Q9K_ERR_OK);
    check_u32("mem_add block b", q9k_proc_mem_add(blocks, 2U, &b, 128U), Q9K_ERR_OK);
    check_u32("mem_add full -> MEMFUL", q9k_proc_mem_add(blocks, 2U, &c, 32U), Q9K_ERR_MEMFUL);

    check_u32("mem_remove wrong size -> BPADDR",
              q9k_proc_mem_remove(blocks, 2U, &a, 32U), Q9K_ERR_BPADDR);
    check_u32("mem_remove NULL -> BPADDR",
              q9k_proc_mem_remove(blocks, 2U, NULL, 64U), Q9K_ERR_BPADDR);
    check_u32("mem_remove exact a -> OK",
              q9k_proc_mem_remove(blocks, 2U, &a, 64U), Q9K_ERR_OK);
    check_u32("mem_remove a again -> BPADDR",
              q9k_proc_mem_remove(blocks, 2U, &a, 64U), Q9K_ERR_BPADDR);
    check_u32("mem_add reuses freed slot",
              q9k_proc_mem_add(blocks, 2U, &c, 32U), Q9K_ERR_OK);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     main
 * Description:  Runs all q9k_proc host unit tests and reports check/failure totals.
 * Parameter:    void
 * Return:       int                              0 when all checks pass, 1 otherwise
 *-------------------------------------------------------------------------------------------------*/
int main(void)
{
    test_pid_alloc();
    test_states_and_relations();
    test_mem_blocks();
    printf("test_q9k_proc: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
