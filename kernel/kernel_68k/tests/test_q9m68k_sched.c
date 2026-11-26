//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_sched.c
//
// Description:  Host test of q9m68k_sched.c. Current process, queue heads and slice cell are
//               redirected to test buffers before the include.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-26| 0.11| No switch inside a manager service                                       | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <string.h>

static unsigned char g_fakeGlobals[0x2000];

#define Q9_D_PROC               ((unsigned long)(g_fakeGlobals + 0x000))
#define Q9M_READYQ_SENTINEL_ADDR             ((unsigned long)(g_fakeGlobals + 0x008))
// System minimum priority (real address $55E) redirected to the test buffer.
#define Q9M_SCHED_MINPTY_ADDR                ((unsigned long)(g_fakeGlobals + 0x1F00))
#define Q9M_SCHED_MAXAGE_ADDR                ((unsigned long)(g_fakeGlobals + 0x1F20))  // maximum age
#define Q9M_SCHED_SLICE_ADDR    ((unsigned long)(g_fakeGlobals + 0x010))
#define Q9M_SCHED_NOSWITCH_ADDR ((unsigned long)(g_fakeGlobals + 0x1F10))  // no-switch cell
#define Q9M_WAITQ_SENTINEL_ADDR ((unsigned long)(g_fakeGlobals + 0x018))  // wait queue head
#define Q9M_SLEEPQ_SENTINEL_ADDR ((unsigned long)(g_fakeGlobals + 0x020))  // sleep queue head
// Sleep ticks on an own test offset, clear of the queue links and of the byte fields
// priority/age/state ($18..$1D) of the real layout (Q9_u32 has 8 bytes on this host).
#define Q9M_PROCDESC_SLEEPTICKS_OFF 0x20UL

// Queue links 8 bytes apart (real: $30/$34).
#define Q9M_READYQ_NEXT_OFF     0x40UL
#define Q9M_READYQ_PREV_OFF     0x48UL

#define Q9M_TEST_DESC_SIZE      96UL  // must be > Q9M_READYQ_PREV_OFF+8
#define Q9M_PROCDESC_PREEMPT_OFF 0x50UL // pre-emption counter (kernel: $3AC), inside the test size

// Q9M_AlarmTick and Q9M_ClockTick (own test suites) are called once per tick; counting stubs.
static int g_alarmTicks;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AlarmTick
// Description:  Stub: counts ticks.
// Parameter:    none
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_AlarmTick(void) { g_alarmTicks++; return 0; }

static int g_clockTicks;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ClockTick
// Description:  Stub: counts ticks.
// Parameter:    none
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_ClockTick(void) { g_clockTicks++; return 0; }

#include "q9m68k_sched.c"

static int failures = 0;

//-------------------------------------------------------------------------------------------------
// Function:     checkU32
// Description:  Compares a value with the expected one and counts failures.
// Parameter:    const char *label
//               Q9_u32 got
//               Q9_u32 want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkU32(const char *label, Q9_u32 got, Q9_u32 want)
{
    if (got == want) {
        printf("[OK]   %-60s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-60s = %lu (expected %lu)\n", label, (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     checkU16
// Description:  Compares a word with the expected one and counts failures.
// Parameter:    const char *label
//               Q9_u16 got
//               Q9_u16 want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkU16(const char *label, Q9_u16 got, Q9_u16 want)
{
    if (got == want) {
        printf("[OK]   %-60s = %u\n", label, (unsigned)got);
    } else {
        printf("[FAIL] %-60s = %u (expected %u)\n", label, (unsigned)got, (unsigned)want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    static unsigned char pool[3 * Q9M_TEST_DESC_SIZE];
    Q9_u32 base = (Q9_u32)(unsigned long)pool;
    Q9_u32 p1 = base + 0 * Q9M_TEST_DESC_SIZE;
    Q9_u32 p2 = base + 1 * Q9M_TEST_DESC_SIZE;
    Q9_u32 p3 = base + 2 * Q9M_TEST_DESC_SIZE;
    Q9_u32 picked;

    memset(g_fakeGlobals, 0, sizeof(g_fakeGlobals));
    memset(pool, 0, sizeof(pool));

    // Q9M_SchedReschedule decrements the sleep queue on every tick, so its head must be an empty
    // ring before the first call.
    Q9M_SetU32(Q9M_SLEEPQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF, Q9M_SLEEPQ_SENTINEL_ADDR);
    Q9M_SetU32(Q9M_SLEEPQ_SENTINEL_ADDR + Q9M_READYQ_PREV_OFF, Q9M_SLEEPQ_SENTINEL_ADDR);

    // Ready queue head as empty ring (as Q9M_InitEmptyQueue does).
    Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF, Q9M_READYQ_SENTINEL_ADDR);
    Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_PREV_OFF, Q9M_READYQ_SENTINEL_ADDR);

    // Three processes with different priorities: p1=5, p2=1, p3=10.
    *(volatile Q9_u8 *)(p1 + Q9M_PROCDESC_PRIORITY_OFF) = 5;
    *(volatile Q9_u8 *)(p2 + Q9M_PROCDESC_PRIORITY_OFF) = 1;
    *(volatile Q9_u8 *)(p3 + Q9M_PROCDESC_PRIORITY_OFF) = 10;

    // Case 1: insert sets age = priority.
    Q9M_SchedInsert(p1);
    checkU16("Q9M_SchedInsert(p1, prio 5) sets age=5", Q9M_GetU16(p1 + Q9M_PROCDESC_AGE_OFF), 5);
    Q9M_SchedInsert(p2);
    checkU16("Q9M_SchedInsert(p2, prio 1) sets age=1", Q9M_GetU16(p2 + Q9M_PROCDESC_AGE_OFF), 1);
    Q9M_SchedInsert(p3);
    checkU16("Q9M_SchedInsert(p3, prio 10) sets age=10", Q9M_GetU16(p3 + Q9M_PROCDESC_AGE_OFF), 10);

    // Case 2: Q9M_SchedPickHighestAge picks the highest age (p3) regardless of order and removes
    // it from the queue.
    picked = Q9M_SchedPickHighestAge();
    checkU32("Q9M_SchedPickHighestAge picks p3 (highest age)", picked, p3);
    checkU32("p1 follows the head now (p3 removed)",
             Q9M_GetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF), p1);

    // Put p3 back; its age falls back to its priority (10), as after a time slice.
    Q9M_SchedInsert(p3);

    // Case 3: Q9M_SchedAgeAll raises ALL entries (no current process yet, Q9_D_PROC is 0).
    Q9M_SchedAgeAll();
    checkU16("after Q9M_SchedAgeAll: p1.age = 6 (5+1)", Q9M_GetU16(p1 + Q9M_PROCDESC_AGE_OFF), 6);
    checkU16("after Q9M_SchedAgeAll: p2.age = 2 (1+1)", Q9M_GetU16(p2 + Q9M_PROCDESC_AGE_OFF), 2);
    checkU16("after Q9M_SchedAgeAll: p3.age = 11 (10+1)", Q9M_GetU16(p3 + Q9M_PROCDESC_AGE_OFF), 11);

    // Case 3b: maximum age. Active (> 0) it splits the processes: priority >= max age does not
    // age, lower ones age up to max age. p1=5/age 6, p2=1/age 2, p3=10/age 11 (from case 3).
    Q9M_SetU16(Q9M_SCHED_MAXAGE_ADDR, 7);
    Q9M_SchedAgeAll();
    checkU16("MaxAge=7: p3 (prio 10 >= 7) does not age", Q9M_GetU16(p3 + Q9M_PROCDESC_AGE_OFF), 11);
    checkU16("MaxAge=7: p1 (prio 5 < 7) ages, 6 -> 7", Q9M_GetU16(p1 + Q9M_PROCDESC_AGE_OFF), 7);
    checkU16("MaxAge=7: p2 (prio 1 < 7) ages, 2 -> 3", Q9M_GetU16(p2 + Q9M_PROCDESC_AGE_OFF), 3);
    Q9M_SchedAgeAll();
    checkU16("MaxAge=7: p1 stays at the limit 7", Q9M_GetU16(p1 + Q9M_PROCDESC_AGE_OFF), 7);
    Q9M_SchedAgeAll(); Q9M_SchedAgeAll(); Q9M_SchedAgeAll(); Q9M_SchedAgeAll(); Q9M_SchedAgeAll();
    checkU16("MaxAge=7: p2 reaches the limit 7 and no more", Q9M_GetU16(p2 + Q9M_PROCDESC_AGE_OFF), 7);
    checkU16("MaxAge=7: p3 never aged beyond its priority", Q9M_GetU16(p3 + Q9M_PROCDESC_AGE_OFF), 11);
    Q9M_SetU16(Q9M_SCHED_MAXAGE_ADDR, 0);
    Q9M_SchedAgeAll();
    checkU16("MaxAge=0 (off): normal aging again (p3 11 -> 12)", Q9M_GetU16(p3 + Q9M_PROCDESC_AGE_OFF), 12);
    checkU16("MaxAge=0: p1 7 -> 8", Q9M_GetU16(p1 + Q9M_PROCDESC_AGE_OFF), 8);
    // Restore the state for case 4: p1=6, p2=2, p3=11 as before 3b
    Q9M_SetU16(p1 + Q9M_PROCDESC_AGE_OFF, 6);
    Q9M_SetU16(p2 + Q9M_PROCDESC_AGE_OFF, 2);
    Q9M_SetU16(p3 + Q9M_PROCDESC_AGE_OFF, 11);

    // Case 4: Q9M_SchedReschedule with time left (slice > 0): no switch, slice decremented.
    Q9M_SetU16(Q9M_SCHED_SLICE_ADDR, 2);
    Q9M_SetU32(Q9_D_PROC, 0);  // no running process in this step yet
    checkU32("reschedule with slice=2 -> no switch (0)", Q9M_SchedReschedule(), 0);
    checkU16("slice afterwards = 1", Q9M_GetU16(Q9M_SCHED_SLICE_ADDR), 1);
    checkU32("reschedule with slice=1 -> no switch (0)", Q9M_SchedReschedule(), 0);
    checkU16("slice afterwards = 0", Q9M_GetU16(Q9M_SCHED_SLICE_ADDR), 0);

    // Case 4b: slice 0 and processes ready, but the interrupted code was an interrupt itself
    // (no-switch cell <> 0): no switch, slice stays 0, Q9_D_PROC and queue unchanged.
    Q9M_SetU32(Q9M_SCHED_NOSWITCH_ADDR, 1UL);
    checkU32("reschedule in interrupt context -> no switch (0)", Q9M_SchedReschedule(), 0);
    checkU16("... slice stays 0", Q9M_GetU16(Q9M_SCHED_SLICE_ADDR), 0);
    checkU32("... Q9_D_PROC unchanged (0)", Q9M_GetU32(Q9_D_PROC), 0);
    Q9M_SetU32(Q9M_SCHED_NOSWITCH_ADDR, 0UL);

    // Case 5: slice is 0: the next reschedule picks the highest age (p3, 12 after the aging in
    // this call) and sets Q9_D_PROC.
    picked = Q9M_SchedReschedule();
    checkU32("reschedule at slice=0 picks p3 (highest age)", picked, p3);
    checkU32("Q9_D_PROC points to p3 now", Q9M_GetU32(Q9_D_PROC), p3);
    checkU16("slice reloaded after the switch (2)", Q9M_GetU16(Q9M_SCHED_SLICE_ADDR), Q9M_SCHED_TSLICE);

    // Case 6: p3 runs, its slice is used up, p1/p2 wait: p1 (age 7 after this round) wins over
    // p2 (age 3). p3 itself goes back into the queue with age = priority = 10.
    Q9M_SetU16(Q9M_SCHED_SLICE_ADDR, 0);
    picked = Q9M_SchedReschedule();
    checkU32("reschedule picks p1 (age 7 > age 3 of p2)", picked, p1);
    checkU32("Q9_D_PROC points to p1 now", Q9M_GetU32(Q9_D_PROC), p1);
    checkU16("p3 went back into the queue with age = priority (10)",
             Q9M_GetU16(p3 + Q9M_PROCDESC_AGE_OFF), 10);

    // Case 6b: p1 runs inside a manager service (pre-emption counter > 0), its slice is over and
    // p2/p3 are ready: no switch, the slice stays 0; once the service is over the next tick
    // switches.
    Q9M_SetU32(p1 + Q9M_PROCDESC_PREEMPT_OFF, 1UL);
    Q9M_SetU16(Q9M_SCHED_SLICE_ADDR, 0);
    checkU32("reschedule inside a manager service -> no switch (0)", Q9M_SchedReschedule(), 0);
    checkU32("... Q9_D_PROC still p1", Q9M_GetU32(Q9_D_PROC), p1);
    checkU16("... slice stays 0", Q9M_GetU16(Q9M_SCHED_SLICE_ADDR), 0);
    Q9M_SetU32(p1 + Q9M_PROCDESC_PREEMPT_OFF, 0UL);
    picked = Q9M_SchedReschedule();
    checkU32("after the service the next tick switches", picked != 0 && picked != p1, 1);
    Q9M_SetU16(Q9M_SCHED_SLICE_ADDR, 0);
    Q9M_SetU32(Q9_D_PROC, p1);

    // Case 7: only ONE process ready (empty queue): reschedule returns 0 (no switch), the slice
    // is reloaded anyway.
    {
        Q9_u32 solo = base;  // reuse p1 as the only test process
        Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF, Q9M_READYQ_SENTINEL_ADDR);
        Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_PREV_OFF, Q9M_READYQ_SENTINEL_ADDR);
        Q9M_SetU32(Q9_D_PROC, solo);
        Q9M_SetU16(Q9M_SCHED_SLICE_ADDR, 0);
        checkU32("reschedule with an empty queue -> no switch (0)", Q9M_SchedReschedule(), 0);
        checkU32("Q9_D_PROC unchanged (the same process runs on)",
                 Q9M_GetU32(Q9_D_PROC), solo);
        checkU16("slice reloaded anyway (2)", Q9M_GetU16(Q9M_SCHED_SLICE_ADDR), Q9M_SCHED_TSLICE);
    }

    // Case 8: Q9M_SchedFirstPick, the entry for the very first start (no current process to put
    // back). Of three fresh processes the highest age (= priority) wins and becomes Q9_D_PROC.
    {
        Q9_u32 picked8;

        Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF, Q9M_READYQ_SENTINEL_ADDR);
        Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_PREV_OFF, Q9M_READYQ_SENTINEL_ADDR);
        Q9M_SetU32(Q9_D_PROC, 0);

        Q9M_SchedInsert(p1);  // prio 5
        Q9M_SchedInsert(p2);  // prio 1
        Q9M_SchedInsert(p3);  // prio 10

        Q9M_SetU16(Q9M_SCHED_SLICE_ADDR, 0);  // the cleared start state at boot

        picked8 = Q9M_SchedFirstPick();
        checkU32("Q9M_SchedFirstPick picks p3 (highest priority/age)", picked8, p3);
        checkU32("Q9_D_PROC points to p3 afterwards", Q9M_GetU32(Q9_D_PROC), p3);
        checkU32("p3 was removed from the ready queue (head.next == p1)",
                 Q9M_GetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF), p1);
        checkU16("Q9M_SchedFirstPick loads the slice (else a switch at the first tick)",
                 Q9M_GetU16(Q9M_SCHED_SLICE_ADDR), Q9M_SCHED_TSLICE);
    }

    // Case 9: Q9M_SchedFirstPick with an empty queue returns 0, Q9_D_PROC stays untouched.
    {
        Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF, Q9M_READYQ_SENTINEL_ADDR);
        Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_PREV_OFF, Q9M_READYQ_SENTINEL_ADDR);
        Q9M_SetU32(Q9_D_PROC, 0);

        checkU32("Q9M_SchedFirstPick with an empty queue -> 0", Q9M_SchedFirstPick(), 0);
        checkU32("Q9_D_PROC stays 0", Q9M_GetU32(Q9_D_PROC), 0);
    }

    // Case 10: Q9M_WaitQInsert/Q9M_WaitQRemove, a queue separate from the ready queue with the
    // same next/prev links (p1/p2 reused as plain descriptor slots).
    {
        Q9M_SetU32(Q9M_WAITQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF, Q9M_WAITQ_SENTINEL_ADDR);
        Q9M_SetU32(Q9M_WAITQ_SENTINEL_ADDR + Q9M_READYQ_PREV_OFF, Q9M_WAITQ_SENTINEL_ADDR);

        Q9M_WaitQInsert(p1);
        checkU32("Q9M_WaitQInsert(p1): head.next == p1",
                 Q9M_GetU32(Q9M_WAITQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF), p1);

        Q9M_WaitQInsert(p2);
        checkU32("Q9M_WaitQInsert(p2): head.prev == p2 (appended)",
                 Q9M_GetU32(Q9M_WAITQ_SENTINEL_ADDR + Q9M_READYQ_PREV_OFF), p2);
        checkU32("Q9M_WaitQInsert(p2): p1.next == p2 (linked)",
                 Q9M_GetU32(p1 + Q9M_READYQ_NEXT_OFF), p2);

        Q9M_WaitQRemove(p1);
        checkU32("Q9M_WaitQRemove(p1): head.next == p2 (p1 removed)",
                 Q9M_GetU32(Q9M_WAITQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF), p2);

        Q9M_WaitQRemove(p2);
        checkU32("Q9M_WaitQRemove(p2): wait queue empty again (head.next == head)",
                 Q9M_GetU32(Q9M_WAITQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF), Q9M_WAITQ_SENTINEL_ADDR);
        checkU32("the ready queue is untouched by the wait queue (head.next == head)",
                 Q9M_GetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF), Q9M_READYQ_SENTINEL_ADDR);
    }

    // Case 11: Q9M_SleepQInsert/Q9M_SleepQDecrementAll, a queue separate from ready and wait
    // queue (p1/p2/p3 reused as plain descriptor slots).
    {
        Q9M_SetU32(Q9M_SLEEPQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF, Q9M_SLEEPQ_SENTINEL_ADDR);
        Q9M_SetU32(Q9M_SLEEPQ_SENTINEL_ADDR + Q9M_READYQ_PREV_OFF, Q9M_SLEEPQ_SENTINEL_ADDR);
        Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF, Q9M_READYQ_SENTINEL_ADDR);
        Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_PREV_OFF, Q9M_READYQ_SENTINEL_ADDR);

        // p1: countdown 3, needs 3 decrements until woken.
        *(unsigned char *)(p1 + Q9M_PROCDESC_STATE_OFF) = 's';
        Q9M_SetU32(p1 + Q9M_PROCDESC_SLEEPTICKS_OFF, 3);
        // p2: sentinel Q9M_SLEEP_INFINITE, must NEVER be woken.
        *(unsigned char *)(p2 + Q9M_PROCDESC_STATE_OFF) = 's';
        Q9M_SetU32(p2 + Q9M_PROCDESC_SLEEPTICKS_OFF, Q9M_SLEEP_INFINITE);
        // p3: countdown 1, wakes at the FIRST decrement.
        *(unsigned char *)(p3 + Q9M_PROCDESC_STATE_OFF) = 's';
        Q9M_SetU32(p3 + Q9M_PROCDESC_SLEEPTICKS_OFF, 1);

        Q9M_SleepQInsert(p1);
        Q9M_SleepQInsert(p2);
        Q9M_SleepQInsert(p3);

        Q9M_SleepQDecrementAll();  // tick 1: p3 wakes (1->0), p1: 3->2, p2 untouched
        checkU32("tick 1: p3 moved to the ready queue (head.next == p3)",
                 Q9M_GetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF), p3);
        checkU32("tick 1: p3.state back to 'a'",
                 (Q9_u32)*(unsigned char *)(p3 + Q9M_PROCDESC_STATE_OFF), (Q9_u32)'a');
        checkU32("tick 1: p1.SleepTicks == 2 (3->2)", Q9M_GetU32(p1 + Q9M_PROCDESC_SLEEPTICKS_OFF), 2);
        checkU32("tick 1: p2.SleepTicks stays Q9M_SLEEP_INFINITE (never decremented)",
                 Q9M_GetU32(p2 + Q9M_PROCDESC_SLEEPTICKS_OFF), Q9M_SLEEP_INFINITE);
        checkU32("tick 1: p1 still in the sleep queue (head.next == p1)",
                 Q9M_GetU32(Q9M_SLEEPQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF), p1);

        Q9M_SleepQDecrementAll();  // tick 2: p1: 2->1
        Q9M_SleepQDecrementAll();  // tick 3: p1: 1->0, wakes
        checkU32("tick 3: p1 moved to the ready queue too",
                 (Q9_u32)*(unsigned char *)(p1 + Q9M_PROCDESC_STATE_OFF), (Q9_u32)'a');
        checkU32("tick 3: the sleep queue holds only p2 (head.next == p2)",
                 Q9M_GetU32(Q9M_SLEEPQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF), p2);

        Q9M_SleepQDecrementAll();  // tick 4: p2 (forever) stays untouched
        checkU32("tick 4: p2 stays in the sleep queue (never woken)",
                 Q9M_GetU32(Q9M_SLEEPQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF), p2);
        checkU32("tick 4: p2.state stays 's'",
                 (Q9_u32)*(unsigned char *)(p2 + Q9M_PROCDESC_STATE_OFF), (Q9_u32)'s');
    }

    // Minimum priority: a process is stopped by lowering its priority below the limit. 0 means
    // no limit (the system boots that way).
    {
        static unsigned char mpPool[2 * Q9M_TEST_DESC_SIZE];
        Q9_u32 mpBase = (Q9_u32)(unsigned long)mpPool;
        Q9_u32 lo = mpBase;
        Q9_u32 hi = mpBase + Q9M_TEST_DESC_SIZE;

        printf("\n--- Minimum priority ---\n");
        memset(mpPool, 0, sizeof(mpPool));
        Q9M_SetU8(lo + Q9M_PROCDESC_PRIORITY_OFF, 3);  // low
        Q9M_SetU8(hi + Q9M_PROCDESC_PRIORITY_OFF, 9);  // high

        Q9M_SetU16(Q9M_SCHED_MINPTY_ADDR, 0);
        Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF, Q9M_READYQ_SENTINEL_ADDR);
        Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_PREV_OFF, Q9M_READYQ_SENTINEL_ADDR);
        Q9M_SchedInsert(lo);
        Q9M_SchedInsert(hi);
        checkU32("without a limit the higher priority wins",
                 Q9M_SchedPickHighestAge(), hi);

        Q9M_SetU16(Q9M_SCHED_MINPTY_ADDR, 5);
        checkU32("below the limit nobody is picked",
                 Q9M_SchedPickHighestAge(), 0);

        // Stopped is not forgotten: after removing the limit the same process can be picked again
        // (it stayed in the ready queue all the time).
        Q9M_SetU16(Q9M_SCHED_MINPTY_ADDR, 0);
        checkU32("after removing the limit it runs again",
                 Q9M_SchedPickHighestAge(), lo);

        // Exactly on the limit counts as runnable (>=, not >).
        Q9M_SchedInsert(lo);
        Q9M_SetU16(Q9M_SCHED_MINPTY_ADDR, 3);
        checkU32("exactly on the limit it runs on",
                 Q9M_SchedPickHighestAge(), lo);

        Q9M_SetU16(Q9M_SCHED_MINPTY_ADDR, 0);

        // Q$SPrior and scheduler: a process already waiting in the ready queue gets the new age
        // at once.
        Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF, Q9M_READYQ_SENTINEL_ADDR);
        Q9M_SetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_PREV_OFF, Q9M_READYQ_SENTINEL_ADDR);
        Q9M_SetU8(lo + Q9M_PROCDESC_PRIORITY_OFF, 2);
        Q9M_SchedInsert(lo);
        Q9M_SchedSetPriority(lo, 12);
        checkU16("a waiting process gets the new age at once",
                 Q9M_GetU16(lo + Q9M_PROCDESC_AGE_OFF), 12);
        checkU32("the reprioritized process can still be picked",
                 Q9M_SchedPickHighestAge(), lo);
    }

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
