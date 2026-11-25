//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_sema.c
//
// Description:  Host test of Q$Sema (q9m68k_sema.c): wait queue handling and the split of work with
//               the user code, not the process switch itself (Q9M_ProcAProc is a counting stub;
//               putting to sleep is done on the assembler side).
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

static unsigned char g_cells[0x400];
#define CELL(off) ((unsigned long)(g_cells + (off)))

#define Q9_D_PROC              CELL(0x000)
#define Q9M_SEMA_SCRATCH_PTR   CELL(0x020)
#define Q9M_SEMA_SCRATCH_OP    CELL(0x040)
#define Q9M_SEMA_SCRATCH_ERROR CELL(0x060)
#define Q9M_SEMA_SCRATCH_OK    CELL(0x080)
#define Q9M_SEMA_SCRATCH_SLEEP CELL(0x0A0)
#define Q9M_SEMA_SCRATCH_NEXT  CELL(0x0C0)
#define Q9M_PROCDESC_STATE_OFF 56UL

// Field offsets widened for the test: Q9_u32 has 8 bytes on this host.
#define Q9M_SEMA_OFF_VALUE   0UL
#define Q9M_SEMA_OFF_LOCK    8UL
#define Q9M_SEMA_OFF_QNEXT  16UL
#define Q9M_SEMA_OFF_QPREV  24UL
#define Q9M_SEMA_OFF_LENGTH 32UL
#define Q9M_SEMA_OFF_OWNER  40UL
#define Q9M_READYQ_NEXT_OFF 48UL

// No process switch on the host: counting stubs.
static int g_aprocCalls;
static unsigned long g_aprocLast;
static int g_aprocFails;

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcAProc
// Description:  Stub: counts activations, can be made to fail.
// Parameter:    Q9_u32 desc
//               Q9_u16 *outError
// Return:       int
//-------------------------------------------------------------------------------------------------
int Q9M_ProcAProc(Q9_u32 desc, Q9_u16 *outError)
{
    g_aprocCalls++;
    g_aprocLast = desc;
    if (g_aprocFails) { *outError = 0xE4; return 0; }
    return 1;
}

// The scheduler returns a fixed "next" process: the test checks THAT a switch is chosen.
static unsigned long g_nextPick;
static int g_pickCalls;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedFirstPick
// Description:  Stub: returns the fixed next process.
// Parameter:    none
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_SchedFirstPick(void) { g_pickCalls++; return g_nextPick; }

#include "q9m68k_sema.c"

static int failures;
static unsigned char g_sema[128];
static unsigned char g_procs[4][128];

#define SEMA    ((Q9_u32)(unsigned long)g_sema)
#define PROC(i) ((Q9_u32)(unsigned long)g_procs[i])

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
// Description:  Clears cells, semaphore, processes and stub counters.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void reset(void)
{
    memset(g_cells, 0, sizeof g_cells);
    memset(g_sema, 0, sizeof g_sema);
    memset(g_procs, 0, sizeof g_procs);
    g_aprocCalls = 0; g_aprocLast = 0; g_aprocFails = 0;
    g_pickCalls = 0; g_nextPick = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     qlen
// Description:  Queue length.
// Parameter:    none
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
static Q9_u32 qlen(void)  { return Q9M_GetU32(SEMA + Q9M_SEMA_OFF_LENGTH); }
//-------------------------------------------------------------------------------------------------
// Function:     qhead
// Description:  Queue head.
// Parameter:    none
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
static Q9_u32 qhead(void) { return Q9M_GetU32(SEMA + Q9M_SEMA_OFF_QNEXT); }
//-------------------------------------------------------------------------------------------------
// Function:     qtail
// Description:  Queue tail.
// Parameter:    none
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
static Q9_u32 qtail(void) { return Q9M_GetU32(SEMA + Q9M_SEMA_OFF_QPREV); }

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    printf("== Q$Sema ==\n");

    // The wait queue
    reset();
    check("a fresh queue is empty", qlen(), 0);
    check("and has no head", qhead(), 0);

    Q9M_SemaEnqueue(SEMA, PROC(0));
    check("after the first enqueue the length is 1", qlen(), 1);
    check("the head is the first process", qhead(), PROC(0));
    check("the tail too", qtail(), PROC(0));

    Q9M_SemaEnqueue(SEMA, PROC(1));
    Q9M_SemaEnqueue(SEMA, PROC(2));
    check("after three enqueues the length is 3", qlen(), 3);
    check("the head stays the first", qhead(), PROC(0));
    check("the tail is the last enqueued", qtail(), PROC(2));

    // Order matters: placed at the end of the wait queue, first come first served (a queue
    // that adds at the front starves the first waiter).
    check("the first enqueued is taken first", Q9M_SemaDequeue(SEMA), PROC(0));
    check("then the second", Q9M_SemaDequeue(SEMA), PROC(1));
    check("then the third", Q9M_SemaDequeue(SEMA), PROC(2));
    check("then the queue is empty", qlen(), 0);
    check("and returns 0", Q9M_SemaDequeue(SEMA), 0);
    check("the tail is reset too", qtail(), 0);

    // An emptied queue must be usable again (a stale tail would hang the next waiter on a
    // process long gone).
    Q9M_SemaEnqueue(SEMA, PROC(3));
    check("after emptying it takes entries again", qhead(), PROC(3));
    check("with the right tail", qtail(), PROC(3));
    check("and length 1", qlen(), 1);

    // P through the bridge
    reset();
    Q9M_SetU32(Q9_D_PROC, PROC(0));
    Q9M_SetU32(Q9M_SEMA_SCRATCH_PTR, SEMA);
    Q9M_SetU32(Q9M_SEMA_SCRATCH_OP, 1);
    Q9M_SysSemaImpl();
    check("P reports success", Q9M_GetU32(Q9M_SEMA_SCRATCH_OK), 1);
    check("and requests sleeping", Q9M_GetU32(Q9M_SEMA_SCRATCH_SLEEP), 1);
    check("nobody was woken", (Q9_u32)g_aprocCalls, 0);
    // The first part only decides; queueing waits until the assembler side has saved the
    // registers (else the process waits with a stale stack pointer).
    check("nobody is queued yet", qlen(), 0);
    check("and no process switch chosen yet", (Q9_u32)g_pickCalls, 0);

    Q9M_SysSemaWaitImpl();
    check("the second part queues the caller", qhead(), PROC(0));
    check("its state is 'p' (semaphore queue)",
          (Q9_u32)*(unsigned char *)(PROC(0) + Q9M_PROCDESC_STATE_OFF), 'p');
    check("and a process switch was chosen", (Q9_u32)g_pickCalls, 1);

    // A second waiter queues behind.
    Q9M_SetU32(Q9_D_PROC, PROC(1));
    Q9M_SysSemaImpl();
    Q9M_SysSemaWaitImpl();
    check("a second waiter comes behind", qtail(), PROC(1));
    check("the length is right", qlen(), 2);

    // V through the bridge
    Q9M_SetU32(Q9M_SEMA_SCRATCH_OP, 2);
    Q9M_SysSemaImpl();
    check("V reports success", Q9M_GetU32(Q9M_SEMA_SCRATCH_OK), 1);
    check("and wakes exactly one process", (Q9_u32)g_aprocCalls, 1);
    check("the one waiting first", (Q9_u32)g_aprocLast, PROC(0));
    check("which is out of the queue", qhead(), PROC(1));
    check("V does NOT put the caller to sleep",
          Q9M_GetU32(Q9M_SEMA_SCRATCH_SLEEP), 0);

    Q9M_SysSemaImpl();
    check("a second V wakes the next", (Q9_u32)g_aprocLast, PROC(1));
    check("then the queue is empty", qlen(), 0);

    // V without waiter is NOT an error: things may have changed between the caller's lock test
    // and the call.
    Q9M_SysSemaImpl();
    check("V without waiter is no error", Q9M_GetU32(Q9M_SEMA_SCRATCH_OK), 1);
    check("and wakes nobody else", (Q9_u32)g_aprocCalls, 2);

    // A failed activation is a real error (the waiter would stay forever otherwise).
    reset();
    Q9M_SetU32(Q9_D_PROC, PROC(0));
    Q9M_SetU32(Q9M_SEMA_SCRATCH_PTR, SEMA);
    Q9M_SetU32(Q9M_SEMA_SCRATCH_OP, 1);
    Q9M_SysSemaImpl();
    Q9M_SysSemaWaitImpl();
    g_aprocFails = 1;
    Q9M_SetU32(Q9M_SEMA_SCRATCH_OP, 2);
    Q9M_SysSemaImpl();
    check("a failed wake is reported",
          Q9M_GetU32(Q9M_SEMA_SCRATCH_OK), 0);
    check("with the error code of the wake attempt",
          Q9M_GetU32(Q9M_SEMA_SCRATCH_ERROR), 0xE4);

    // Refusals
    reset();
    Q9M_SetU32(Q9_D_PROC, PROC(0));
    Q9M_SetU32(Q9M_SEMA_SCRATCH_PTR, 0);
    Q9M_SetU32(Q9M_SEMA_SCRATCH_OP, 1);
    Q9M_SysSemaImpl();
    check("a null pointer is refused", Q9M_GetU32(Q9M_SEMA_SCRATCH_OK), 0);
    check("with $D2", Q9M_GetU32(Q9M_SEMA_SCRATCH_ERROR), 0xD2);

    Q9M_SetU32(Q9M_SEMA_SCRATCH_PTR, SEMA);
    Q9M_SetU32(Q9M_SEMA_SCRATCH_OP, 3);
    Q9M_SysSemaImpl();
    check("an unknown operation is refused",
          Q9M_GetU32(Q9M_SEMA_SCRATCH_OK), 0);
    check("with $D0", Q9M_GetU32(Q9M_SEMA_SCRATCH_ERROR), 0xD0);

    Q9M_SetU32(Q9M_SEMA_SCRATCH_OP, 0);
    Q9M_SysSemaImpl();
    check("operation 0 likewise: init/term need no kernel",
          Q9M_GetU32(Q9M_SEMA_SCRATCH_OK), 0);

    // P without a running process: nobody to put to sleep; a silent success would leave the
    // caller waiting for a wake that never comes.
    reset();
    Q9M_SetU32(Q9_D_PROC, 0);
    Q9M_SetU32(Q9M_SEMA_SCRATCH_PTR, SEMA);
    Q9M_SetU32(Q9M_SEMA_SCRATCH_OP, 1);
    Q9M_SysSemaImpl();
    check("P without a running process is refused",
          Q9M_GetU32(Q9M_SEMA_SCRATCH_OK), 0);
    check("instead of hanging a waiter nowhere", qlen(), 0);

    printf("\n%s\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED");
    return failures ? 1 : 0;
}
