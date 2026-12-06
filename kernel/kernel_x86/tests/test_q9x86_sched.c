//-------------------------------------------------------------------------------------------------
// File:         test_q9x86_sched.c
//
// Description:  Host tests for the process table and the scheduler queues (q9x86_proc.c,
//               q9x86_sched.c).
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_proc.h"
#include "q9x86_errno.h"

#include <assert.h>

//-------------------------------------------------------------------------------------------------
// Function:     make_process
// Description:  Allocate a descriptor with the given priority.
// Parameter:    Q9X_ProcTable *table             table
//               uint16_t priority                priority
// Return:       Q9X_Process *                    process
//-------------------------------------------------------------------------------------------------
static Q9X_Process *make_process(Q9X_ProcTable *table, uint16_t priority)
{
    Q9X_Process *p = NULL;

    assert(Q9X_ProcAlloc(table, &p) == Q9_ERR_OK);
    p->priority = priority;
    return p;
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Host test of q9x86_sched.c.
// Parameter:    void                             no parameter
// Return:       int                              0 when all checks passed
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9X_Process storage[5];
    Q9X_ProcTable table;
    Q9X_Sched sched;
    Q9X_Process *idle;
    Q9X_Process *a;
    Q9X_Process *b;
    Q9X_Process *c;
    Q9X_Process *extra = NULL;
    int i;

    /* ---- process table -------------------------------------------------- */
    Q9X_ProcTableInit(&table, storage, 5U);
    idle = make_process(&table, 0U);
    a = make_process(&table, 100U);
    b = make_process(&table, 100U);
    c = make_process(&table, 200U);
    assert(idle->id == 1U && a->id == 2U && c->id == 4U && table.in_use == 4U);
    assert(Q9X_ProcLookup(&table, 2U) == a);
    assert(Q9X_ProcLookup(&table, 0U) == NULL);
    assert(Q9X_ProcLookup(&table, 5U) == NULL);       /* free slot */
    assert(Q9X_ProcLookup(&table, 6U) == NULL);       /* out of range */
    assert(Q9X_ProcAlloc(&table, &extra) == Q9_ERR_OK && extra->id == 5U);
    assert(Q9X_ProcAlloc(&table, &extra) == Q9_ERR_PRCFUL);
    assert(Q9X_ProcFree(&table, Q9X_ProcLookup(&table, 5U)) == Q9_ERR_OK);
    assert(Q9X_ProcFree(&table, &storage[4]) == Q9_ERR_IPRCID);  /* twice */
    assert(table.in_use == 4U);

    /* ---- per-process memory block list ------------------------------------ */
    for (i = 0; i < (int)Q9X_PROC_MEMBLOCKS; ++i)
        assert(Q9X_ProcMemAdd(a, &storage[i % 5], 16U * (size_t)(i + 1))
               == Q9_ERR_OK);
    assert(Q9X_ProcMemAdd(a, &storage[0], 16U) == Q9_ERR_MEMFUL);
    assert(Q9X_ProcMemRemove(a, &storage[1], 16U) == Q9_ERR_BPADDR);  /* size */
    assert(Q9X_ProcMemRemove(a, NULL, 0U) == Q9_ERR_BPADDR);
    assert(Q9X_ProcMemRemove(b, &storage[1], 32U) == Q9_ERR_BPADDR);  /* owner */
    assert(Q9X_ProcMemRemove(a, &storage[1], 32U) == Q9_ERR_OK);
    assert(Q9X_ProcMemRemove(a, &storage[1], 32U) == Q9_ERR_BPADDR);  /* twice */
    assert(Q9X_ProcMemAdd(a, &storage[1], 48U) == Q9_ERR_OK);         /* reuse */
    for (i = 0; i < (int)Q9X_PROC_MEMBLOCKS; ++i)
        a->blocks[i].address = NULL;

    /* ---- activation order and preemption request ------------------------- */
    Q9X_SchedInit(&sched, idle, 2U);
    assert(sched.current == idle && idle->state == Q9X_PROC_RUNNING);
    Q9X_SchedActivate(&sched, a);
    assert(sched.resched == 1U);                 /* idle is running */
    Q9X_SchedActivate(&sched, b);
    Q9X_SchedActivate(&sched, c);
    assert(a->age == 102U && b->age == 101U && c->age == 200U);
    assert(Q9X_ProcFree(&table, a) == Q9_ERR_IPRCID);  /* still queued */

    assert(Q9X_SchedSwitch(&sched) == c);        /* highest age first */
    assert(c->state == Q9X_PROC_RUNNING && sched.resched == 0U);

    /* ---- time slicing with aging ----------------------------------------- */
    assert(Q9X_SchedTick(&sched) == 0);          /* slice 2 -> 1 */
    assert(Q9X_SchedTick(&sched) == 1);          /* slice used up */
    assert(Q9X_SchedSwitch(&sched) == c);        /* 200 still beats 103/102 */
    assert(a->age == 103U && b->age == 102U && c->ticks == 2U);

    /* A sleeping high-priority process lets the others run in turn. */
    Q9X_SchedSleep(&sched, c, 5U);
    assert(sched.resched == 1U && c->state == Q9X_PROC_SLEEPING);
    assert(Q9X_SchedSwitch(&sched) == a);
    assert(Q9X_SchedTick(&sched) == 0);
    assert(Q9X_SchedTick(&sched) == 1);
    assert(Q9X_SchedSwitch(&sched) == b);        /* b aged past a's priority */
    assert(a->state == Q9X_PROC_ACTIVE && a->age == 100U);

    /* c wakes after 5 ticks in total and preempts by priority. */
    assert(Q9X_SchedTick(&sched) == 0);          /* tick 3 of c's sleep */
    assert(Q9X_SchedTick(&sched) == 1);          /* tick 4, slice of b over */
    assert(Q9X_SchedSwitch(&sched) == a);
    assert(c->state == Q9X_PROC_SLEEPING);
    assert(Q9X_SchedTick(&sched) == 1);          /* tick 5: c is due */
    assert(c->state == Q9X_PROC_ACTIVE);
    assert(Q9X_SchedSwitch(&sched) == c);

    /* ---- sleep queue: delta encoding, early wake, indefinite sleep ------- */
    Q9X_SchedSleep(&sched, c, 0U);               /* indefinite */
    assert(Q9X_SchedSwitch(&sched) != c);
    assert(Q9X_SchedWake(&sched, c) == Q9_ERR_OK);
    assert(Q9X_SchedWake(&sched, c) == Q9_ERR_IPRCID);
    while (Q9X_SchedSwitch(&sched) != c) {
        /* rotate until c runs again */
    }
    Q9X_SchedSleep(&sched, c, 10U);
    assert(Q9X_SchedSwitch(&sched) == a || sched.current == b);
    {
        Q9X_Process *running = sched.current;
        Q9X_Process *other = running == a ? b : a;

        Q9X_SchedSleep(&sched, running, 4U);
        assert(Q9X_SchedSwitch(&sched) == other);
        Q9X_SchedSleep(&sched, other, 7U);
        assert(Q9X_SchedSwitch(&sched) == idle);  /* everybody sleeps */
        /* Delta list: 4, then +3 (=7), then +3 (=10). */
        assert(running->sleep_delta == 4U && other->sleep_delta == 3U &&
               c->sleep_delta == 3U);

        /* Waking the middle sleeper passes its delta to the successor. */
        assert(Q9X_SchedWake(&sched, other) == Q9_ERR_OK);
        assert(c->sleep_delta == 6U);
        assert(Q9X_SchedSwitch(&sched) == other);
        for (i = 0; i < 3; ++i)
            (void)Q9X_SchedTick(&sched);
        assert(running->state == Q9X_PROC_SLEEPING);
        (void)Q9X_SchedTick(&sched);             /* tick 4 */
        assert(running->state == Q9X_PROC_ACTIVE);
        for (i = 0; i < 5; ++i)
            (void)Q9X_SchedTick(&sched);
        assert(c->state == Q9X_PROC_SLEEPING);
        (void)Q9X_SchedTick(&sched);             /* tick 10 */
        assert(c->state == Q9X_PROC_ACTIVE);
    }

    /* ---- termination: a dead process is not requeued ---------------------- */
    while (Q9X_SchedSwitch(&sched) != c) {
        /* rotate until c runs */
    }
    c->state = Q9X_PROC_DEAD;
    assert(Q9X_SchedSwitch(&sched) != c);
    assert(c->link.next == &c->link);
    assert(Q9X_ProcFree(&table, c) == Q9_ERR_OK);
    assert(sched.ticks == 17U);

    /* ---- removal from the queues (kill of a queued process) -------------- */
    {
        Q9X_Process *running = sched.current;
        Q9X_Process *queued = running == a ? b : a;

        /* Active queue member. */
        assert(queued->state == Q9X_PROC_ACTIVE);
        Q9X_SchedRemove(&sched, queued);
        assert(queued->link.next == &queued->link);
        assert(Q9X_SchedSwitch(&sched) == running);   /* nobody else left */

        /* Timed sleepers: the successor inherits the removed delta. */
        Q9X_SchedSleep(&sched, queued, 3U);
        Q9X_SchedSleep(&sched, running, 8U);
        assert(running->sleep_delta == 5U);
        Q9X_SchedRemove(&sched, queued);
        assert(running->sleep_delta == 8U && queued->sleep_delta == 0U);
        Q9X_SchedRemove(&sched, queued);              /* no-op when unqueued */
        assert(Q9X_SchedSwitch(&sched) == idle);

        /* ---- minimum priority ------------------------------------------- */
        Q9X_SchedRemove(&sched, running);             /* out of the sleep queue */
        running->priority = 50U;
        queued->priority = 100U;
        Q9X_SchedSetMinPriority(&sched, 80U);
        sched.resched = 0U;
        Q9X_SchedActivate(&sched, running);           /* below the minimum */
        assert(sched.resched == 0U && running->state == Q9X_PROC_ACTIVE);
        assert(Q9X_SchedTick(&sched) == 0);           /* nothing may run */
        assert(Q9X_SchedSwitch(&sched) == idle);
        Q9X_SchedActivate(&sched, queued);            /* at/above: runs */
        assert(sched.resched == 1U);
        assert(Q9X_SchedSwitch(&sched) == queued);
        assert(Q9X_SchedTick(&sched) == 0);
        assert(Q9X_SchedTick(&sched) == 0);           /* slice over, nobody
                                                         else may run */
        assert(Q9X_SchedSwitch(&sched) == queued);
        running->isr_depth = 2U;                      /* inside a service */
        assert(Q9X_SchedTick(&sched) == 0);
        assert(Q9X_SchedTick(&sched) == 1);
        running->isr_depth = 1U;
        sched.resched = 0U;
        Q9X_SchedSetMinPriority(&sched, 0U);          /* lowered: runs again */
        assert(sched.resched == 1U);
        Q9X_SchedSleep(&sched, queued, 0U);
        assert(Q9X_SchedSwitch(&sched) == running);

        /* ---- max_age cap: age increments by 1 up to max_age, never jumps to priority ---- */
        Q9X_SchedRemove(&sched, queued);
        sched.max_age = 10U;
        queued->priority = 20U;
        Q9X_SchedActivate(&sched, queued);            /* age starts at priority (20) */
        queued->age = 2U;                             /* simulate lower age while waiting */
        running->priority = 5U;
        Q9X_SchedActivate(&sched, running);           /* queued must age 2 -> 3, not jump to 20 */
        assert(queued->age == 3U);
        queued->age = 10U;
        Q9X_SchedRemove(&sched, running);
        Q9X_SchedActivate(&sched, running);           /* capped at max_age (10) */
        assert(queued->age == 10U);
        queued->age = 20U;
        Q9X_SchedRemove(&sched, running);
        Q9X_SchedActivate(&sched, running);           /* already above max_age stays unchanged */
        assert(queued->age == 20U);
        sched.max_age = 0U;
    }
    return 0;
}
