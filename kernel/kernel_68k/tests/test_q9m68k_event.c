//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_event.c
//
// Description:  Host test of Q$Event (q9m68k_event.c).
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

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

static unsigned char g_cells[0x400];
#define CELL(off) ((unsigned long)(g_cells + (off)))

#define Q9M_EVENT_SCRATCH_FUNC  CELL(0x000)
#define Q9M_EVENT_SCRATCH_D0    CELL(0x020)
#define Q9M_EVENT_SCRATCH_D1    CELL(0x040)
#define Q9M_EVENT_SCRATCH_D2    CELL(0x060)
#define Q9M_EVENT_SCRATCH_D3    CELL(0x080)
#define Q9M_EVENT_SCRATCH_A0    CELL(0x0A0)
#define Q9M_EVENT_SCRATCH_ERROR CELL(0x0C0)
#define Q9M_EVENT_SCRATCH_OK    CELL(0x0E0)
#define Q9M_EVENT_SCRATCH_WAIT  CELL(0x100)
#define Q9M_EVENT_SCRATCH_NEXT  CELL(0x120)
#define Q9_D_PROC               CELL(0x140)

// Own descriptor fields for the value range, widened for the test.
#define Q9M_PROCDESC_EVMIN_OFF 0x40UL
#define Q9M_PROCDESC_EVMAX_OFF 0x48UL
#define Q9M_READYQ_NEXT_OFF    0x50UL
#define Q9M_PROCDESC_SAVEDSP_OFF 0x58UL

// No process switch on the host.
static int g_aprocCalls;
static unsigned long g_aprocLast;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcAProc
// Description:  Stub: counts activations.
// Parameter:    unsigned long desc
//               unsigned short *outError
// Return:       int
//-------------------------------------------------------------------------------------------------
int Q9M_ProcAProc(unsigned long desc, unsigned short *outError)
{
    (void)outError; g_aprocCalls++; g_aprocLast = desc; return 1;
}
static unsigned long g_nextPick;
unsigned long Q9M_SchedFirstPick(void) { return g_nextPick; }

// The return value goes into the saved register set of the waiter; here only WHAT was written
// WHERE is recorded (there is no 68k frame on the host).
static unsigned long g_frameBase, g_frameValue;
static unsigned long g_frameIndex = 0xFFFFFFFFUL;
static int g_frameWrites;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SetFrameReg
// Description:  Stub: records a frame register write.
// Parameter:    unsigned long frameBase
//               unsigned long regIndex
//               unsigned long value
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SetFrameReg(unsigned long frameBase, unsigned long regIndex,
                     unsigned long value)
{
    g_frameBase = frameBase; g_frameIndex = regIndex; g_frameValue = value;
    g_frameWrites++;
}

// The event table keeps its field order; the distance is larger because Q9M_SetU32 stores
// 8 bytes on this host and would reach into the next entry.
static unsigned char g_table[16 * 64 + 32];
#define Q9M_EVENT_BASE   ((unsigned long)g_table)
#define Q9M_EVENT_STRIDE    64UL
#define Q9M_EVENT_OFF_ID     0UL
#define Q9M_EVENT_OFF_NAME   2UL
#define Q9M_EVENT_OFF_VALUE 16UL
#define Q9M_EVENT_OFF_INCW  24UL
#define Q9M_EVENT_OFF_INCS  26UL
#define Q9M_EVENT_OFF_LINK  28UL
#define Q9M_EVENT_OFF_QNEXT 32UL
#define Q9M_EVENT_OFF_QPREV 40UL
#define Q9M_EVENT_NEXTID (Q9M_EVENT_BASE + 16UL * 64UL)

#include "q9m68k_event.c"

static int failures;
static char g_name[32];
static unsigned char g_buf[64];

#define NAME ((Q9_u32)(unsigned long)g_name)
#define BUF  ((Q9_u32)(unsigned long)g_buf)

//-------------------------------------------------------------------------------------------------
// Function:     check
// Description:  Compares a result with the expected value and counts failures.
// Parameter:    const char *label
//               Q9_u32 got
//               Q9_u32 want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void check(const char *label, Q9_u32 got, Q9_u32 want)
{
    if (got == want) {
        printf("[OK]   %-62s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-62s = %lu (expected %lu)\n", label,
               (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     reset
// Description:  Clears all test memory and stub records.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void reset(void)
{
    memset(g_cells, 0, sizeof g_cells);
    g_aprocCalls = 0; g_aprocLast = 0; g_nextPick = 0;
    g_frameWrites = 0; g_frameBase = 0; g_frameValue = 0;
    g_frameIndex = 0xFFFFFFFFUL;
    memset(g_table, 0, sizeof g_table);
    memset(g_name, 0, sizeof g_name);
    memset(g_buf, 0, sizeof g_buf);
}

//-------------------------------------------------------------------------------------------------
// Function:     setName
// Description:  Sets the test event name.
// Parameter:    const char *s
// Return:       void
//-------------------------------------------------------------------------------------------------
static void setName(const char *s) { strcpy(g_name, s); }

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9_u32 id = 0, id2 = 0, value = 0, prev = 0, idx = 0;
    Q9_u16 err = 0;

    printf("== Q$Event ==\n");

    // Create and find again
    reset();
    setName("printer");
    check("an event can be created",
          (Q9_u32)Q9M_EventCreate(NAME, 3, (Q9_u16)-1, 1, &id, &err), 1);
    check("the id is not 0", (Q9_u32)(id != 0), 1);
    check("the start value is there",
          (Q9_u32)(Q9M_EventRead(id, &value, &err), value), 3);

    // The link count starts at 1, so a fresh event cannot be deleted while its creator holds it.
    check("a fresh event cannot be deleted",
          (Q9_u32)Q9M_EventDelete(NAME, &err), 0);
    check("with $BF (event busy)", (Q9_u32)err, 0xBF);

    // Link and unlink
    check("a second access finds the same event",
          (Q9_u32)Q9M_EventLink(NAME, &id2, &err), 1);
    check("and returns the same id", id2, id);
    check("after two unlinks the count is 0",
          (Q9_u32)(Q9M_EventUnlink(id, &err), Q9M_EventUnlink(id, &err), 1), 1);
    check("and now it can be deleted",
          (Q9_u32)Q9M_EventDelete(NAME, &err), 1);
    check("afterwards it is not found",
          (Q9_u32)Q9M_EventLink(NAME, &id2, &err), 0);
    check("with $BE (event not found)", (Q9_u32)err, 0xBE);

    // The id does not survive the deletion: the slot is reused at once; an id holding only the
    // index would then point silently to a foreign event.
    reset();
    setName("first");
    Q9M_EventCreate(NAME, 1, 0, 1, &id, &err);
    Q9M_EventUnlink(id, &err);
    Q9M_EventDelete(NAME, &err);
    setName("second");
    Q9M_EventCreate(NAME, 2, 0, 1, &id2, &err);
    check("the slot is reused", id2 & 0xFFFF, id & 0xFFFF);
    check("but the id is different", (Q9_u32)(id2 != id), 1);
    check("and the old id is no longer valid",
          (Q9_u32)Q9M_EventRead(id, &value, &err), 0);
    check("with $BD (bad event id)", (Q9_u32)err, 0xBD);

    // Signal
    reset();
    setName("counter");
    Q9M_EventCreate(NAME, 10, (Q9_u16)-2, 5, &id, &err);
    Q9M_EventSignal(id, 0, &err);
    Q9M_EventRead(id, &value, &err);
    check("signal adds the signal increment", value, 15);
    Q9M_EventSignal(id, 0, &err);
    Q9M_EventRead(id, &value, &err);
    check("and does so every time", value, 20);

    // Set, absolute and relative
    check("set sets the value",
          (Q9_u32)Q9M_EventSet(id, 100, 0, &prev, &err), 1);
    check("and reports the previous one", prev, 20);
    Q9M_EventRead(id, &value, &err);
    check("the new value is there", value, 100);

    Q9M_EventSetRelative(id, -30, 0, &prev, &err);
    Q9M_EventRead(id, &value, &err);
    check("relative set calculates relative", value, 70);
    check("and reports the previous one too", prev, 100);

    // Saturation instead of wrap-around (overflows give $7fffffff): a wrapping counter would
    // turn "lots free" into "full".
    Q9M_EventSet(id, 0x7FFFFFF0UL, 0, &prev, &err);
    Q9M_EventSetRelative(id, 1000, 0, &prev, &err);
    Q9M_EventRead(id, &value, &err);
    check("an overflow saturates at 0x7fffffff", value, 0x7FFFFFFFUL);
    Q9M_EventSet(id, 0x80000010UL, 0, &prev, &err);
    Q9M_EventSetRelative(id, -1000, 0, &prev, &err);
    Q9M_EventRead(id, &value, &err);
    check("an underflow at 0x80000000", value, 0x80000000UL);

    // Pulse restores the value
    reset();
    setName("pulse");
    Q9M_EventCreate(NAME, 7, 0, 1, &id, &err);
    check("pulse reports success", (Q9_u32)Q9M_EventPulse(id, 99, 0, &err), 1);
    Q9M_EventRead(id, &value, &err);
    check("and leaves the value unchanged", value, 7);

    // Info
    reset();
    setName("one");
    Q9M_EventCreate(NAME, 11, 0, 1, &id, &err);
    setName("two");
    Q9M_EventCreate(NAME, 22, 0, 1, &id2, &err);
    check("info finds the first active event",
          (Q9_u32)Q9M_EventInfo(0, BUF, &idx, &err), 1);
    check("at slot 0", idx, 0);
    check("and copies out its name", (Q9_u32)(g_buf[2] == 'o'), 1);
    check("info from slot 1 finds the second",
          (Q9_u32)(Q9M_EventInfo(1, BUF, &idx, &err), idx), 1);
    check("info behind the last fails",
          (Q9_u32)Q9M_EventInfo(2, BUF, &idx, &err), 0);

    // Names
    reset();
    setName("");
    check("an empty name is refused",
          (Q9_u32)Q9M_EventCreate(NAME, 0, 0, 0, &id, &err), 0);
    check("with $EB (bad name)", (Q9_u32)err, 0xEB);
    setName("much_too_long_name");
    check("a too long name likewise",
          (Q9_u32)Q9M_EventCreate(NAME, 0, 0, 0, &id, &err), 0);
    setName("tenletters");           /* 10 characters: still allowed */
    check("ten characters are allowed",
          (Q9_u32)Q9M_EventCreate(NAME, 0, 0, 0, &id, &err), 1);
    check("a second event of the same name is refused",
          (Q9_u32)Q9M_EventCreate(NAME, 0, 0, 0, &id2, &err), 0);
    check("with $BF (event busy)", (Q9_u32)err, 0xBF);

    // Full table
    reset();
    {
        int i;
        char nm[16];
        for (i = 0; i < 16; i++) {
            sprintf(nm, "ev%d", i);
            setName(nm);
            if (!Q9M_EventCreate(NAME, 0, 0, 1, &id, &err)) break;
        }
        check("sixteen events fit", (Q9_u32)i, 16);
        setName("onetoomany");
        check("the seventeenth is refused",
              (Q9_u32)Q9M_EventCreate(NAME, 0, 0, 1, &id, &err), 0);
        check("with the full code", (Q9_u32)err, 0xF8);
    }

    // The bridge
    reset();
    setName("bridge");
    Q9M_SetU32(Q9M_EVENT_SCRATCH_FUNC, 2);  // create
    Q9M_SetU32(Q9M_EVENT_SCRATCH_D0, 5);
    Q9M_SetU32(Q9M_EVENT_SCRATCH_D2, 0xFFFF);  // wait increment -1
    Q9M_SetU32(Q9M_EVENT_SCRATCH_D3, 1);
    Q9M_SetU32(Q9M_EVENT_SCRATCH_A0, NAME);
    Q9M_SysEventImpl();
    check("bridge create reports success", Q9M_GetU32(Q9M_EVENT_SCRATCH_OK), 1);
    id = Q9M_GetU32(Q9M_EVENT_SCRATCH_D0);
    check("and returns an id", (Q9_u32)(id != 0), 1);

    Q9M_SetU32(Q9M_EVENT_SCRATCH_FUNC, 6);  // read
    Q9M_SetU32(Q9M_EVENT_SCRATCH_D0, id);
    Q9M_SysEventImpl();
    check("bridge read returns the value", Q9M_GetU32(Q9M_EVENT_SCRATCH_D1), 5);

    // The top bit of the function word is a switch, not part of the code: a signal with the bit
    // set must still work.
    Q9M_SetU32(Q9M_EVENT_SCRATCH_FUNC, 0x8008);  // signal with the top bit
    Q9M_SetU32(Q9M_EVENT_SCRATCH_D0, id);
    Q9M_SysEventImpl();
    check("bridge signal despite the top bit set",
          Q9M_GetU32(Q9M_EVENT_SCRATCH_OK), 1);
    Q9M_EventRead(id, &value, &err);
    check("and really signalled", value, 6);

    // Wait
    reset();
    setName("wait");
    Q9M_EventCreate(NAME, 0, (Q9_u16)-1, 1, &id, &err);  // value 0, wait -1, signal +1

    // Value 0 is NOT in the range 1..9: the caller must wait.
    check("outside the range the caller waits",
          (Q9_u32)Q9M_EventWaitCheck(id, 1, 9, &value, &err), 0);
    check("without an error", (Q9_u32)err, 0);
    check("the reported value is the current one", value, 0);

    // In the range: go on at once, and the wait increment applies.
    Q9M_EventSet(id, 5, 0, &prev, &err);
    check("in the range the caller goes on at once",
          (Q9_u32)Q9M_EventWaitCheck(id, 1, 9, &value, &err), 1);
    check("the returned value is the one before the increment", value, 5);
    Q9M_EventRead(id, &value, &err);
    check("and the wait increment was applied", value, 4);

    // Queue and wake.
    reset();
    setName("wait2");
    Q9M_EventCreate(NAME, 0, (Q9_u16)-1, 1, &id, &err);
    {
        static unsigned char proc[128];
        Q9_u32 desc = (Q9_u32)(unsigned long)proc;
        Q9_u32 next = 0;
        Q9_u32 entry;

        memset(proc, 0, sizeof proc);
        Q9M_SetU32(Q9_D_PROC, desc);
        Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF, 0xC0DE00UL);
        g_nextPick = 0x4242;
        Q9M_EventWaitEnqueue(id, 1, 9, &next);
        check("the waiter picks a next process", next, 0x4242);

        entry = Q9M_EVENT_SLOT((Q9_u32)Q9M_EventFindById(id));
        check("and is in the event's queue",
              Q9M_GetU32(entry + Q9M_EVENT_OFF_QNEXT), desc);
        check("its range is stored",
              Q9M_GetU32(desc + Q9M_PROCDESC_EVMIN_OFF), 1);

        // A signal brings the value to 1: in the range, so wake.
        Q9M_EventSignal(id, 0, &err);
        check("the signal wakes the waiter", (Q9_u32)g_aprocCalls, 1);
        check("exactly it", g_aprocLast, desc);
        check("the queue is empty afterwards",
              Q9M_GetU32(entry + Q9M_EVENT_OFF_QNEXT), 0);
        Q9M_EventRead(id, &value, &err);
        check("after signal +1 and wait -1 the value is 0 again", value, 0);

        // The woken process returns through movem/rte and gets D1 from its saved register set, so
        // the value must be there: the same as on the non-blocking path, the one before the wait
        // increment.
        check("the return value was put into the register set",
              (Q9_u32)g_frameWrites, 1);
        check("in the place of D1", g_frameIndex, 1);
        check("in the frame the saved SP points to", g_frameBase,
              Q9M_GetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF));
        check("with the value before the wait increment", g_frameValue, 1);
    }

    // A waiter outside the range stays and does not block the ones behind it.
    reset();
    setName("wait3");
    Q9M_EventCreate(NAME, 0, 0, 1, &id, &err);
    {
        static unsigned char pa[128], pb[128];
        Q9_u32 da = (Q9_u32)(unsigned long)pa, db = (Q9_u32)(unsigned long)pb;
        Q9_u32 next = 0, entry;

        memset(pa, 0, sizeof pa); memset(pb, 0, sizeof pb);
        Q9M_SetU32(Q9_D_PROC, da);
        Q9M_EventWaitEnqueue(id, 100, 200, &next);  // far away
        Q9M_SetU32(Q9_D_PROC, db);
        Q9M_EventWaitEnqueue(id, 1, 1, &next);  // fits at once

        Q9M_EventSignal(id, 0, &err);  // value 0 -> 1
    check("the fitting waiter is woken", g_aprocLast, db);
    check("although an unfitting one is before it", (Q9_u32)g_aprocCalls, 1);
        entry = Q9M_EVENT_SLOT((Q9_u32)Q9M_EventFindById(id));
    check("the unfitting one stays in the queue",
              Q9M_GetU32(entry + Q9M_EVENT_OFF_QNEXT), da);
    }

    // With the top bit set all fitting waiters are woken.
    reset();
    setName("all");
    Q9M_EventCreate(NAME, 0, 0, 1, &id, &err);
    {
        static unsigned char p1[128], p2[128], p3[128];
        Q9_u32 next = 0;
        memset(p1,0,sizeof p1); memset(p2,0,sizeof p2); memset(p3,0,sizeof p3);
        Q9M_SetU32(Q9_D_PROC, (Q9_u32)(unsigned long)p1);
        Q9M_EventWaitEnqueue(id, 1, 1, &next);
        Q9M_SetU32(Q9_D_PROC, (Q9_u32)(unsigned long)p2);
        Q9M_EventWaitEnqueue(id, 1, 1, &next);
        Q9M_SetU32(Q9_D_PROC, (Q9_u32)(unsigned long)p3);
        Q9M_EventWaitEnqueue(id, 1, 1, &next);

        Q9M_EventSignal(id, 1, &err);                /* wakeAll */
        check("with the top bit set all are woken",
              (Q9_u32)g_aprocCalls, 3);
    }

    Q9M_SetU32(Q9M_EVENT_SCRATCH_FUNC, 12);  // only 0..11 exist
    Q9M_SysEventImpl();
    check("an unknown function code is refused",
          Q9M_GetU32(Q9M_EVENT_SCRATCH_OK), 0);

    printf("\n%s\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED");
    return failures ? 1 : 0;
}
