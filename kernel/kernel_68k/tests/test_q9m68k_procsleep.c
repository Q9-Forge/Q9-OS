//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_procsleep.c
//
// Description:  Host test of q9m68k_procsleep.c (Q$Sleep, Q$Send, Q$SigMask, Q$Icpt). The scheduler
//               functions are counting stubs: only the tick conversion and branch logic of
//               q9m68k_procsleep.c is checked.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <string.h>

static unsigned char g_fakeGlobals[0x2000];

#define Q9_D_PROC ((unsigned long)(g_fakeGlobals + 0x000))
#define Q9M_SIGMASK_SCRATCH_LEVEL   ((unsigned long)(g_fakeGlobals + 0x1A00))
#define Q9M_SIGMASK_SCRATCH_ERROR   ((unsigned long)(g_fakeGlobals + 0x1A20))
#define Q9M_SIGMASK_SCRATCH_SUCCESS ((unsigned long)(g_fakeGlobals + 0x1A40))
// P$SigVec ($28) and P$SigDat ($2C) are only 4 bytes apart; widened here (Q9_u32 has 8 bytes).
#define Q9M_PROCDESC_SIGVEC_OFF 0x100UL
#define Q9M_PROCDESC_SIGDAT_OFF 0x120UL
#define Q9M_ICPT_SCRATCH_VEC        ((unsigned long)(g_fakeGlobals + 0x1A60))
#define Q9M_ICPT_SCRATCH_DAT        ((unsigned long)(g_fakeGlobals + 0x1A80))
#define Q9M_ICPT_SCRATCH_PENDING    ((unsigned long)(g_fakeGlobals + 0x1AA0))

// Fields widened to 8-byte steps (Q9_u32 has 8 bytes on this host).
#define Q9M_PROCDESC_STATE_OFF      0x00UL  // stays real: one byte only
#define Q9M_PROCDESC_SLEEPTICKS_OFF 0x08UL
#define Q9M_PROCDESC_SAVEDSP_OFF    0x10UL

#define Q9M_TEST_DESC_SIZE 0x240UL  // up to P$SigLvl ($210)

// Counting stubs.
static int g_schedInsertCalls = 0;
static unsigned long g_schedInsertLastDesc = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedInsert
// Description:  Stub: counts insertions.
// Parameter:    unsigned long desc
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SchedInsert(unsigned long desc)
{
    g_schedInsertCalls++;
    g_schedInsertLastDesc = desc;
}

static int g_sleepQInsertCalls = 0;
static unsigned long g_sleepQInsertLastDesc = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SleepQInsert
// Description:  Stub: counts sleep queue insertions.
// Parameter:    unsigned long desc
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SleepQInsert(unsigned long desc)
{
    g_sleepQInsertCalls++;
    g_sleepQInsertLastDesc = desc;
}

static unsigned long g_schedFirstPickReturn = 0xDEADBEEFUL;
// Q9M_ProcSend uses Q9M_ProcLookup/Q9M_SchedWake: stubs here (the test covers Q9M_ProcSleep,
// not the wake effect).
static unsigned long g_lookupResult;
unsigned long Q9M_ProcLookup(unsigned short pid) { (void)pid; return g_lookupResult; }
static int g_wakeCalls;
static unsigned long g_wakeLast;
void Q9M_SchedWake(unsigned long desc) { g_wakeCalls++; g_wakeLast = desc; }

// Q9M_ProcSend also calls Q9M_IcptDeliver (tested in test_q9m68k_icpt.c); here it only counts
// that delivery is tried for a receiver that is not running.
static int g_icptCalls;
static unsigned long g_icptLastDesc;
static unsigned g_icptLastSignal;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_IcptDeliver
// Description:  Stub: records the delivery attempt.
// Parameter:    unsigned long desc
//               unsigned short signal
// Return:       int
//-------------------------------------------------------------------------------------------------
int Q9M_IcptDeliver(unsigned long desc, unsigned short signal)
{
    g_icptCalls++;
    g_icptLastDesc = desc;
    g_icptLastSignal = signal;
    return 0;  // "no routine set", as before
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedFirstPick
// Description:  Stub: returns the preset next process.
// Parameter:    none
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_SchedFirstPick(void)
{
    return g_schedFirstPickReturn;
}

#include "q9m68k_procsleep.c"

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
        printf("[OK]   %-65s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-65s = %lu (expected %lu)\n", label, (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

// Big-endian read (Q9M_SetFrameReg always writes big-endian).
//-------------------------------------------------------------------------------------------------
// Function:     getBE32
// Description:  Reads a big-endian long.
// Parameter:    Q9_u32 addr
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
static Q9_u32 getBE32(Q9_u32 addr)
{
    const Q9_u8 *p = (const Q9_u8 *)addr;
    return ((Q9_u32)p[0] << 24) | ((Q9_u32)p[1] << 16) | ((Q9_u32)p[2] << 8) | (Q9_u32)p[3];
}

//-------------------------------------------------------------------------------------------------
// Function:     resetStubs
// Description:  Resets the stub counters.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void resetStubs(void)
{
    g_schedInsertCalls = 0;
    g_schedInsertLastDesc = 0;
    g_sleepQInsertCalls = 0;
    g_sleepQInsertLastDesc = 0;
    g_schedFirstPickReturn = 0xDEADBEEFUL;
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    static unsigned char pool[Q9M_TEST_DESC_SIZE];
    static unsigned char frame[64];
    Q9_u32 desc = (Q9_u32)(unsigned long)pool;
    Q9_u32 frameBase = (Q9_u32)(unsigned long)frame;
    Q9_u32 next;

    memset(g_fakeGlobals, 0, sizeof(g_fakeGlobals));

    // Case 1: Sleep(0) = forever: state 's', sleep ticks = sentinel, sleep queue, not the ready
    // queue.
    {
        memset(pool, 0xCC, sizeof(pool)); Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0);
        memset(frame, 0xCC, sizeof(frame));
        Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF, frameBase);
        resetStubs();
        g_schedFirstPickReturn = 0x1234;

        next = Q9M_ProcSleep(desc, 0);
        checkU32("C1: result == result of Q9M_SchedFirstPick()", next, 0x1234);
        checkU32("C1: state == 's' (sleeping)", (Q9_u32)Q9M_GetU8(desc + Q9M_PROCDESC_STATE_OFF), (Q9_u32)'s');
        checkU32("C1: SleepTicks == Q9M_SLEEP_INFINITE", Q9M_GetU32(desc + Q9M_PROCDESC_SLEEPTICKS_OFF), Q9M_SLEEP_INFINITE);
        checkU32("C1: Q9M_SleepQInsert was called", (Q9_u32)g_sleepQInsertCalls, 1);
        checkU32("C1: ... with the real descriptor", g_sleepQInsertLastDesc, desc);
        checkU32("C1: Q9M_SchedInsert NOT called (no time slice give-up)", (Q9_u32)g_schedInsertCalls, 0);
        checkU32("C1: frame D0 == 0 (no early wake possible)", getBE32(frameBase + 0 * 4), 0);
    }

    // Case 1b: a signal is pending and the mask is set: Q$Sleep clears the mask, does NOT sleep
    // and delivers the signal.
    {
        memset(pool, 0xCC, sizeof(pool)); Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0);
        memset(frame, 0xCC, sizeof(frame));
        Q9M_SetU8(desc + Q9M_PROCDESC_STATE_OFF, 'a');
        Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF, frameBase);
        Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0xFA);
        Q9M_SetU8(desc + Q9M_PROCDESC_SIGLVL_OFF, 1);
        resetStubs();
        g_icptCalls = 0;
        g_schedFirstPickReturn = 0x4321;

        next = Q9M_ProcSleep(desc, 0);
        checkU32("C1b: result == result of Q9M_SchedFirstPick()", next, 0x4321);
        checkU32("C1b: signal mask cleared", (Q9_u32)Q9M_GetU8(desc + Q9M_PROCDESC_SIGLVL_OFF), 0);
        checkU32("C1b: NOT into the sleep queue", (Q9_u32)g_sleepQInsertCalls, 0);
        checkU32("C1b: back into the ready queue", (Q9_u32)g_schedInsertCalls, 1);
        checkU32("C1b: signal passed to intercept delivery", (Q9_u32)g_icptLastSignal, 0xFA);
        checkU32("C1b: state stays 'a'", (Q9_u32)Q9M_GetU8(desc + Q9M_PROCDESC_STATE_OFF), (Q9_u32)'a');
        Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0);
    }

    // Case 2: Sleep(1) only gives up the time slice: state untouched, ready queue, not the sleep
    // queue.
    {
        memset(pool, 0xCC, sizeof(pool)); Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0);
        memset(frame, 0xCC, sizeof(frame));
        Q9M_SetU8(desc + Q9M_PROCDESC_STATE_OFF, 'a');
        Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF, frameBase);
        resetStubs();
        g_schedFirstPickReturn = 0x5678;

        next = Q9M_ProcSleep(desc, 1);
        checkU32("C2: result == result of Q9M_SchedFirstPick()", next, 0x5678);
        checkU32("C2: state stays 'a' (never really slept)",
                 (Q9_u32)Q9M_GetU8(desc + Q9M_PROCDESC_STATE_OFF), (Q9_u32)'a');
        checkU32("C2: Q9M_SchedInsert was called", (Q9_u32)g_schedInsertCalls, 1);
        checkU32("C2: ... with the real descriptor", g_schedInsertLastDesc, desc);
        checkU32("C2: Q9M_SleepQInsert NOT called", (Q9_u32)g_sleepQInsertCalls, 0);
        checkU32("C2: frame D0 == 0", getBE32(frameBase + 0 * 4), 0);
    }

    // Case 3: Sleep(5): real countdown (n-1 = 4 stored).
    {
        memset(pool, 0xCC, sizeof(pool)); Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0);
        memset(frame, 0xCC, sizeof(frame));
        Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF, frameBase);
        resetStubs();

        next = Q9M_ProcSleep(desc, 5);
        (void)next;
        checkU32("C3: state == 's' (sleeping)", (Q9_u32)Q9M_GetU8(desc + Q9M_PROCDESC_STATE_OFF), (Q9_u32)'s');
        checkU32("C3: SleepTicks == 4 (n-1)", Q9M_GetU32(desc + Q9M_PROCDESC_SLEEPTICKS_OFF), 4);
        checkU32("C3: Q9M_SleepQInsert was called", (Q9_u32)g_sleepQInsertCalls, 1);
    }

    // Case 4: Sleep(2): edge case, smallest real countdown (n-1 = 1).
    {
        memset(pool, 0xCC, sizeof(pool)); Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0);
        memset(frame, 0xCC, sizeof(frame));
        Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF, frameBase);
        resetStubs();

        Q9M_ProcSleep(desc, 2);
        checkU32("C4: SleepTicks == 1 (n-1 for n=2)", Q9M_GetU32(desc + Q9M_PROCDESC_SLEEPTICKS_OFF), 1);
    }

    // Case 5: high bit set: 1/256 seconds -> ticks. 256 (1.0 s) -> 256*25/64 = 100 ticks, exact.
    {
        Q9_u32 val256 = 0x80000000UL | 256UL;

        memset(pool, 0xCC, sizeof(pool)); Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0);
        memset(frame, 0xCC, sizeof(frame));
        Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF, frameBase);
        resetStubs();

        Q9M_ProcSleep(desc, val256);
        checkU32("C5: 256/256 seconds -> countdown of 99 ticks (100-1)",
                 Q9M_GetU32(desc + Q9M_PROCDESC_SLEEPTICKS_OFF), 99);
    }

    // Case 6: high bit set, small value: rounds down to Sleep(1) (time slice give-up).
    {
        Q9_u32 val256 = 0x80000000UL | 3UL;  // 3*25/64 = 1 (rounded down)

        memset(pool, 0xCC, sizeof(pool)); Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0);
        memset(frame, 0xCC, sizeof(frame));
        Q9M_SetU8(desc + Q9M_PROCDESC_STATE_OFF, 'a');
        Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF, frameBase);
        resetStubs();

        Q9M_ProcSleep(desc, val256);
        checkU32("C6: small 1/256 values may round to ticks == 1 -> time slice give-up",
                 (Q9_u32)g_schedInsertCalls, 1);
        checkU32("C6: ... NOT the sleep queue", (Q9_u32)g_sleepQInsertCalls, 0);
    }

    // Q$SigMask (callcode $57) and its interplay with Q$Send. The mask is a COUNTER, so nested
    // critical sections do not remove each other's mask.
    {
        static unsigned char sigDesc[0x400];
        Q9_u32 desc = (Q9_u32)(unsigned long)sigDesc;
        Q9_u16 err;

        printf("\n--- Q$SigMask ---\n");
        memset(sigDesc, 0, sizeof(sigDesc));
        Q9M_SetU32(Q9_D_PROC, desc);
        g_lookupResult = desc;

        checkU32("Q$SigMask sets the mask", (Q9_u32)Q9M_ProcSigMask(1, &err), 1);
        checkU32("mask counter is 1",
              (Q9_u32)Q9M_GetU8(desc + Q9M_PROCDESC_SIGLVL_OFF), 1);
        Q9M_ProcSigMask(1, &err);
        checkU32("setting again raises it to 2 (nested)",
              (Q9_u32)Q9M_GetU8(desc + Q9M_PROCDESC_SIGLVL_OFF), 2);
        Q9M_ProcSigMask(0xFFFFFFFFUL, &err);
        checkU32("-1 lowers it to 1 again",
              (Q9_u32)Q9M_GetU8(desc + Q9M_PROCDESC_SIGLVL_OFF), 1);

        // With the mask set a normal signal is stored but the process is NOT woken.
        g_wakeCalls = 0;
        Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0);
        checkU32("Q$Send succeeds for a masked receiver too",
              (Q9_u32)Q9M_ProcSend(1, 42, &err), 1);
        checkU32("the signal is pending in the descriptor",
              (Q9_u32)Q9M_GetU16(desc + Q9M_PROCDESC_SIGNAL_OFF), 42);
        checkU32("the masked process was NOT woken", (Q9_u32)g_wakeCalls, 0);

        // The kill signal breaks through the mask.
        g_wakeCalls = 0;
        Q9M_ProcSend(1, Q9M_SIGNAL_KILL, &err);
        checkU32("the kill signal breaks through the mask and wakes",
              (Q9_u32)g_wakeCalls, 1);

        // The wake signal too, and it is not stored.
        g_wakeCalls = 0;
        Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0);
        Q9M_ProcSend(1, Q9M_SIGNAL_WAKE, &err);
        checkU32("the wake signal breaks through the mask too", (Q9_u32)g_wakeCalls, 1);
        checkU32("the wake signal is not stored as a signal",
              (Q9_u32)Q9M_GetU16(desc + Q9M_PROCDESC_SIGNAL_OFF), 0);

        // Opening the mask delivers a pending signal now.
        Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 42);
        Q9M_SetU8(desc + Q9M_PROCDESC_SIGLVL_OFF, 1);
        g_wakeCalls = 0;
        Q9M_ProcSigMask(0, &err);
        checkU32("clearing the mask sets the counter to 0",
              (Q9_u32)Q9M_GetU8(desc + Q9M_PROCDESC_SIGLVL_OFF), 0);
        checkU32("and delivers the pending signal", (Q9_u32)g_wakeCalls, 1);

        // Without a pending signal opening wakes nobody.
        Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0);
        Q9M_SetU8(desc + Q9M_PROCDESC_SIGLVL_OFF, 1);
        g_wakeCalls = 0;
        Q9M_ProcSigMask(0, &err);
        checkU32("without a pending signal opening wakes nobody",
              (Q9_u32)g_wakeCalls, 0);

        // -1 below 0 stays at 0 instead of wrapping.
        Q9M_ProcSigMask(0xFFFFFFFFUL, &err);
        checkU32("-1 on an open mask does not go below 0",
              (Q9_u32)Q9M_GetU8(desc + Q9M_PROCDESC_SIGLVL_OFF), 0);

        // Clean failure without a current process.
        Q9M_SetU32(Q9_D_PROC, 0);
        err = 0;
        checkU32("Q$SigMask without a current process fails",
              (Q9_u32)Q9M_ProcSigMask(1, &err), 0);
        checkU32("and reports $E0", (Q9_u32)err, 0x00E0UL);

        // Bridge: full cell width.
        Q9M_SetU32(Q9_D_PROC, desc);
        Q9M_SetU32(Q9M_SIGMASK_SCRATCH_LEVEL, 1);
        Q9M_SysSigMaskImpl();
        checkU32("Q$SigMask bridge reports success in full cell width",
              Q9M_GetU32(Q9M_SIGMASK_SCRATCH_SUCCESS), 1);
        Q9M_SetU32(Q9_D_PROC, 0);
        Q9M_SysSigMaskImpl();
        checkU32("Q$SigMask bridge reports the failure in full cell width",
              Q9M_GetU32(Q9M_SIGMASK_SCRATCH_SUCCESS), 0);
        checkU32("Q$SigMask bridge stores $E0 in full cell width",
              Q9M_GetU32(Q9M_SIGMASK_SCRATCH_ERROR), 0x00E0UL);
    }

    // Q$Icpt (callcode $09): stores routine and data pointer in the descriptor and reports how
    // many signals are pending; the call cannot fail.
    {
        static unsigned char icptDesc[0x400];
        Q9_u32 desc = (Q9_u32)(unsigned long)icptDesc;

        printf("\n--- Q$Icpt ---\n");
        memset(icptDesc, 0, sizeof(icptDesc));
        Q9M_SetU32(Q9_D_PROC, desc);

        checkU32("Q$Icpt reports 0 without a pending signal",
                 Q9M_ProcIcpt(0x11223344UL, 0x55667788UL), 0);
        checkU32("Q$Icpt stores the routine in P$SigVec",
                 Q9M_GetU32(desc + Q9M_PROCDESC_SIGVEC_OFF), 0x11223344UL);
        checkU32("Q$Icpt stores the data pointer in P$SigDat",
                 Q9M_GetU32(desc + Q9M_PROCDESC_SIGDAT_OFF), 0x55667788UL);

        Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 42);
        checkU32("Q$Icpt reports a pending signal",
                 Q9M_ProcIcpt(1, 2), 1);

        Q9M_SetU32(Q9_D_PROC, 0);
        checkU32("Q$Icpt without a current process reports 0 instead of crashing",
                 Q9M_ProcIcpt(1, 2), 0);

        Q9M_SetU32(Q9_D_PROC, desc);
        Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0);
        Q9M_SetU32(Q9M_ICPT_SCRATCH_VEC, 0xAABBCCDDUL);
        Q9M_SetU32(Q9M_ICPT_SCRATCH_DAT, 0xEEFF0011UL);
        Q9M_SysIcptImpl();
        checkU32("Q$Icpt bridge stores the count in the cell",
                 Q9M_GetU32(Q9M_ICPT_SCRATCH_PENDING), 0);
        checkU32("Q$Icpt bridge really set the vector",
                 Q9M_GetU32(desc + Q9M_PROCDESC_SIGVEC_OFF), 0xAABBCCDDUL);
    }

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
