//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_procend.c
//
// Description:  Host test of q9m68k_procend.c. All external dependencies are counting stubs; only
//               the pool scan, zombie and reactivation logic of q9m68k_procend.c itself is checked.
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

// Separate test addresses (Q9_u32 has 8 bytes on this host).
#define Q9M_PROCPOOL_BASE_ADDR  ((unsigned long)(g_fakeGlobals + 0x000))
#define Q9M_PROCPOOL_FREE_ADDR  ((unsigned long)(g_fakeGlobals + 0x010))
#define Q9M_PROCPOOL_COUNT_ADDR ((unsigned long)(g_fakeGlobals + 0x020))
#define Q9_D_PROC               ((unsigned long)(g_fakeGlobals + 0x030))
#define Q9M_WAIT_SCRATCH_CHILDPID   ((unsigned long)(g_fakeGlobals + 0x1F00))
#define Q9M_WAIT_SCRATCH_EXITSTATUS ((unsigned long)(g_fakeGlobals + 0x1F10))
#define Q9M_WAIT_SCRATCH_ERRORCODE  ((unsigned long)(g_fakeGlobals + 0x1F20))
#define Q9M_WAIT_SCRATCH_OUTCOME    ((unsigned long)(g_fakeGlobals + 0x1F30))

// Really only a few bytes apart; widened to 8-byte steps here. Q9M_TEST_DESC_SIZE must hold
// SAVEDSP_OFF plus a frame.
#define Q9M_PROCDESC_STATE_OFF      0x00UL  // stays real: only 1 byte, no overlap
#define Q9M_PROCDESC_PARENT_OFF     0x08UL
#define Q9M_PROCDESC_MODHDR_OFF     0x10UL
#define Q9M_PROCDESC_EXITSTATUS_OFF 0x18UL
#define Q9M_PROCDESC_SAVEDSP_OFF    0x20UL
#define Q9M_PROCDESC_ALLOCBASE_OFF  0x28UL
#define Q9M_PROCDESC_ALLOCSIZE_OFF  0x30UL
#define Q9M_WAIT_SIGNAL_OFF         0x38UL  // signal word
#define Q9M_WAIT_SIGLVL_OFF         0x3AUL  // signal mask byte
// Debug fields (real $2C0 ff.), here in the slot and 8 bytes apart.
#define Q9M_PROCDESC_DBGREG_OFF     0x40UL
#define Q9M_PROCDESC_DBGPAR_OFF     0x48UL
#define Q9M_PROCDESC_DBGINSTR_OFF   0x50UL
#define Q9M_PROCDESC_DBGTOTAL_OFF   0x58UL

#define Q9M_TEST_DESC_SIZE 0x400UL  // $400: trap table ($2D8-$38C) and size table ($38C-$3C8) are in the slot
#define Q9M_TEST_POOL_COUNT 4UL
// MUST match Q9M_TEST_DESC_SIZE: q9m68k_procend.c uses Q9M_PROCDESC_SIZE as pool scan step;
// without this override the scan would run past the test pool.
#define Q9M_PROCDESC_SIZE Q9M_TEST_DESC_SIZE

// Counting stubs for all external dependencies.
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

static unsigned long g_schedFirstPickReturn = 0xDEADBEEFUL;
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

static int g_waitQRemoveCalls = 0;
static unsigned long g_waitQRemoveLastDesc = 0;
// Q9M_ProcWaitDeliver delivers a pending signal (q9m68k_icpt.c); counting stub here.
static unsigned long g_icptDeliverCalls = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_IcptDeliver
// Description:  Stub: counts deliveries.
// Parameter:    unsigned long desc
//               unsigned short signal
// Return:       int
//-------------------------------------------------------------------------------------------------
int Q9M_IcptDeliver(unsigned long desc, unsigned short signal)
{
    (void)desc; (void)signal;
    g_icptDeliverCalls++;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_WaitQRemove
// Description:  Stub: counts removals.
// Parameter:    unsigned long desc
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_WaitQRemove(unsigned long desc)
{
    g_waitQRemoveCalls++;
    g_waitQRemoveLastDesc = desc;
}

static int g_modDirUnlinkCalls = 0;
static unsigned long g_modDirUnlinkLastHdr = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirUnlinkByHeader
// Description:  Stub: counts unlinks.
// Parameter:    unsigned long hdrAddr
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_ModDirUnlinkByHeader(unsigned long hdrAddr)
{
    g_modDirUnlinkCalls++;
    g_modDirUnlinkLastHdr = hdrAddr;
    return 0;
}

static int g_freeMemCalls = 0;
static unsigned long g_freeMemLastAddr = 0;
static unsigned long g_freeMemLastSize = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_FreeMem
// Description:  Stub: records the freed block.
// Parameter:    unsigned long addr
//               unsigned long size
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_FreeMem(unsigned long addr, unsigned long size)
{
    g_freeMemCalls++;
    g_freeMemLastAddr = addr;
    g_freeMemLastSize = size;
}

// Q9M_ProcMemReleaseAll lives in q9m68k_sysmem.c (blocks tracked by Q$SRqMem); counting stub.
static int g_memReleaseAllCalls = 0;
static unsigned long g_memReleaseAllLastOwner = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcMemReleaseAll
// Description:  Stub: counts releases.
// Parameter:    unsigned long owner
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_ProcMemReleaseAll(unsigned long owner)
{
    g_memReleaseAllCalls++;
    g_memReleaseAllLastOwner = owner;
}

// The alarm cleanup lives in q9m68k_alarm.c (covered by test_q9m68k_alarm.c); no-op stub here.
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AlarmCleanupProcess
// Description:  Stub: does nothing.
// Parameter:    unsigned long desc
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_AlarmCleanupProcess(unsigned long desc)
{
    (void)desc;
}

// Path pool redirected for the release paths test.
static unsigned char g_fakePathPoolCell[16];
static unsigned char g_fakePathPoolFreeCell[16];
#define Q9M_PATHPOOL_BASE_ADDR ((unsigned long)g_fakePathPoolCell)
#define Q9M_PATHPOOL_FREE_ADDR ((unsigned long)g_fakePathPoolFreeCell)
static unsigned char g_fakeMgrRefs[64];  // manager reference counts
#define Q9M_MGRREF_ADDR ((unsigned long)g_fakeMgrRefs)
#include "q9m68k_procend.c"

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

// Big-endian read, byte by byte (as Q9M_SetFrameReg writes).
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
// Function:     resetPool
// Description:  Clears the test pool and sets the pool cells.
// Parameter:    unsigned char *pool
//               Q9_u32 poolBase
// Return:       void
//-------------------------------------------------------------------------------------------------
static void resetPool(unsigned char *pool, Q9_u32 poolBase)
{
    memset(pool, 0, Q9M_TEST_POOL_COUNT * Q9M_TEST_DESC_SIZE);
    Q9M_SetU32(Q9M_PROCPOOL_BASE_ADDR, poolBase);
    Q9M_SetU32(Q9M_PROCPOOL_FREE_ADDR, 0);  // not used/checked in this test
    Q9M_SetU32(Q9M_PROCPOOL_COUNT_ADDR, Q9M_TEST_POOL_COUNT);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    static unsigned char pool[Q9M_TEST_POOL_COUNT * Q9M_TEST_DESC_SIZE];
    Q9_u32 poolBase = (Q9_u32)(unsigned long)pool;
    Q9_u32 d0 = poolBase + 0 * Q9M_TEST_DESC_SIZE;
    Q9_u32 d1 = poolBase + 1 * Q9M_TEST_DESC_SIZE;
    Q9_u32 d2 = poolBase + 2 * Q9M_TEST_DESC_SIZE;
    Q9_u32 d3 = poolBase + 3 * Q9M_TEST_DESC_SIZE;

    memset(g_fakeGlobals, 0, sizeof(g_fakeGlobals));

    // Case 1: Q9M_ProcWaitTryReap: the caller (d0) has no children at all -> $E2.
    {
        Q9_u32 childPid = 0xCC;
        Q9_u16 exitStatus = 0xCC;
        Q9_u16 error = 0;
        int reaped;

        resetPool(pool, poolBase);
  // d1/d2/d3 have no parent (ParentDesc == 0)

        reaped = Q9M_ProcWaitTryReap(d0, &childPid, &exitStatus, &error);
        checkU32("C1: Q9M_ProcWaitTryReap without any child -> 0", (Q9_u32)reaped, 0);
        checkU32("C1: *outError == $E2 (no children)", error, Q9M_E_NOCHLD);
    }

    // Case 2: the caller has a living child (state 'a') but no zombie: must block (return 0,
    // *outError stays 0).
    {
        Q9_u32 childPid = 0;
        Q9_u16 exitStatus = 0;
        Q9_u16 error = 0;
        int reaped;

        resetPool(pool, poolBase);
        Q9M_SetU32(d1 + Q9M_PROCDESC_PARENT_OFF, d0);
        Q9M_SetU8(d1 + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ACTIVE);

        reaped = Q9M_ProcWaitTryReap(d0, &childPid, &exitStatus, &error);
        checkU32("C2: living child, no zombie -> 0 (block)", (Q9_u32)reaped, 0);
        checkU32("C2: *outError stays 0 (no error, just block)", error, 0);
    }

    // Case 2b: like C2, but a signal is pending and the mask is set: Q$Wait clears the mask and
    // returns at once with child id 0.
    {
        resetPool(pool, poolBase);
        Q9M_SetU32(d1 + Q9M_PROCDESC_PARENT_OFF, d0);
        Q9M_SetU8(d1 + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ACTIVE);
        Q9M_SetU32(Q9_D_PROC, d0);
        Q9M_SetU8(d0 + Q9M_WAIT_SIGNAL_OFF, 0x00);
        Q9M_SetU8(d0 + Q9M_WAIT_SIGNAL_OFF + 1, 0xFA);
        Q9M_SetU8(d0 + Q9M_WAIT_SIGLVL_OFF, 1);
        Q9M_SetU16(Q9M_WAIT_SCRATCH_CHILDPID, 0x7777);
        Q9M_SysWaitImpl();
        checkU32("C2b: signal pending -> return at once (outcome 1)", Q9M_GetU16(Q9M_WAIT_SCRATCH_OUTCOME), 1);
        checkU32("C2b: child id 0", Q9M_GetU16(Q9M_WAIT_SCRATCH_CHILDPID), 0);
        checkU32("C2b: signal mask cleared", (Q9_u32)Q9M_GetU8(d0 + Q9M_WAIT_SIGLVL_OFF), 0);
        Q9M_SetU8(d0 + Q9M_WAIT_SIGNAL_OFF + 1, 0);
        Q9M_SysWaitImpl();
        checkU32("C2b: without a signal it blocks on (outcome 0)", Q9M_GetU16(Q9M_WAIT_SCRATCH_OUTCOME), 0);
    }

    // Case 3: the caller has a zombie child (d2): reaped at once.
    {
        Q9_u32 childPid = 0;
        Q9_u16 exitStatus = 0;
        Q9_u16 error = 0;
        int reaped;

        resetPool(pool, poolBase);
        Q9M_SetU32(d1 + Q9M_PROCDESC_PARENT_OFF, d0);
        Q9M_SetU8(d1 + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ACTIVE);
        Q9M_SetU32(d2 + Q9M_PROCDESC_PARENT_OFF, d0);
        Q9M_SetU8(d2 + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ZOMBIE);
        Q9M_SetU16(d2 + Q9M_PROCDESC_EXITSTATUS_OFF, 42);
        Q9M_SetU32(Q9M_PROCPOOL_FREE_ADDR, 0x99999999UL);  // marker: must point to d2 after the release

        reaped = Q9M_ProcWaitTryReap(d0, &childPid, &exitStatus, &error);
        checkU32("C3: zombie child found -> 1", (Q9_u32)reaped, 1);
        checkU32("C3: *outChildPid == 3 (d2 = third slot, 1-based)", childPid, 3);
        checkU32("C3: *outExitStatus == 42", exitStatus, 42);
        checkU32("C3: d2 back in the free list (Q9M_PROCPOOL_FREE_ADDR == d2)",
                 Q9M_GetU32(Q9M_PROCPOOL_FREE_ADDR), d2);
        checkU32("C3: d2.ParentDesc reset to 0 (release invariant)",
                 Q9M_GetU32(d2 + Q9M_PROCDESC_PARENT_OFF), 0);
    }

    // Case 4: Q9M_ProcExit: the parent (d1) does NOT wait (state 'a'): the caller (d0) becomes a
    // zombie, no reactivation or release.
    {
        Q9_u32 next;

        resetPool(pool, poolBase);
        g_modDirUnlinkCalls = 0;
        g_schedInsertCalls = 0;
        g_waitQRemoveCalls = 0;
        g_schedFirstPickReturn = d3;  // next process, made up for this test

        Q9M_SetU32(d0 + Q9M_PROCDESC_PARENT_OFF, d1);
        Q9M_SetU32(d0 + Q9M_PROCDESC_MODHDR_OFF, 0x12345678UL);
        Q9M_SetU8(d1 + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ACTIVE);  // the parent still runs, it does not wait

        next = Q9M_ProcExit(d0, 7);
        checkU32("C4: result == result of Q9M_SchedFirstPick()", next, d3);
        checkU32("C4: Q9M_ModDirUnlinkByHeader was called ONCE", (Q9_u32)g_modDirUnlinkCalls, 1);
        checkU32("C4: ... with the real module header value", g_modDirUnlinkLastHdr, 0x12345678UL);
        checkU32("C4: d0.ModuleHdr reset to 0", Q9M_GetU32(d0 + Q9M_PROCDESC_MODHDR_OFF), 0);
        checkU32("C4: d0.State == 'z' (zombie)", (Q9_u32)Q9M_GetU8(d0 + Q9M_PROCDESC_STATE_OFF), (Q9_u32)'z');
        checkU32("C4: d0.ExitStatus == 7", Q9M_GetU16(d0 + Q9M_PROCDESC_EXITSTATUS_OFF), 7);
        checkU32("C4: parent NOT touched (no SchedInsert)", (Q9_u32)g_schedInsertCalls, 0);
        checkU32("C4: no WaitQRemove (the parent does not wait)", (Q9_u32)g_waitQRemoveCalls, 0);
    }

    // Case 5: Q9M_ProcExit: the parent (d1) WAITS (state 'w'): reactivated at once, the child
    // descriptor is released AT ONCE (no zombie state in between).
    {
        Q9_u32 next;
        Q9_u32 parentSP = poolBase + 1000UL;  // own fake frame outside the pool
        static unsigned char parentFrame[64];

        resetPool(pool, poolBase);
        memset(parentFrame, 0, sizeof(parentFrame));
        parentSP = (Q9_u32)(unsigned long)parentFrame;

        g_modDirUnlinkCalls = 0;
        g_schedInsertCalls = 0;
        g_schedInsertLastDesc = 0;
        g_waitQRemoveCalls = 0;
        g_waitQRemoveLastDesc = 0;
        g_schedFirstPickReturn = d3;

        Q9M_SetU32(d1 + Q9M_PROCDESC_PARENT_OFF, d2);  // d1 = child of d2 (parent)
        Q9M_SetU8(d2 + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_WAITING);  // d2 blocks in Q$Wait
        Q9M_SetU32(d2 + Q9M_PROCDESC_SAVEDSP_OFF, parentSP);

        next = Q9M_ProcExit(d1, 99);
        checkU32("C5: result == result of Q9M_SchedFirstPick()", next, d3);
        checkU32("C5: Q9M_WaitQRemove was called with the parent (d2)",
                 (Q9_u32)g_waitQRemoveCalls, 1);
        checkU32("C5: ... exactly with d2", g_waitQRemoveLastDesc, d2);
        checkU32("C5: parent frame D0 == child PID (2, d1 = second slot)",
                 getBE32(parentSP + 0 * 4), 2);
        checkU32("C5: parent frame D1 == exit status (99)",
                 getBE32(parentSP + 1 * 4), 99);
        checkU32("C5: d2.State back to 'a' (active)",
                 (Q9_u32)Q9M_GetU8(d2 + Q9M_PROCDESC_STATE_OFF), (Q9_u32)'a');
        checkU32("C5: Q9M_SchedInsert was called with the parent (d2)",
                 (Q9_u32)g_schedInsertCalls, 1);
        checkU32("C5: ... exactly with d2", g_schedInsertLastDesc, d2);
        checkU32("C5: child descriptor (d1) released AT ONCE (ParentDesc == 0)",
                 Q9M_GetU32(d1 + Q9M_PROCDESC_PARENT_OFF), 0);
        checkU32("C5: d1 back in the free list (Q9M_PROCPOOL_FREE_ADDR == d1)",
                 Q9M_GetU32(Q9M_PROCPOOL_FREE_ADDR), d1);
        // d1.State (offset 0) is not set by Q9M_ProcPoolFree: it shares the place with the free
        // list link, 0 here by chance (the free cell was 0 before, see resetPool). No kernel logic
        // depends on it; zombie scan and Q$Wait rely on ParentDesc only (see C3).
        checkU32("C5: d1.State after release == 0 (free list overlap, see comment)",
                 (Q9_u32)Q9M_GetU8(d1 + Q9M_PROCDESC_STATE_OFF), 0);
    }

    // Case 6: Q9M_ProcExitFreeDeadChildren (through Q9M_ProcExit): the ending process (d0) has a
    // zombie child (d3) nobody can reap any more; it is released together with d0.
    {
        resetPool(pool, poolBase);
        g_schedFirstPickReturn = 0;

        Q9M_SetU32(d0 + Q9M_PROCDESC_PARENT_OFF, 0);  // d0 itself has no parent
        Q9M_SetU32(d3 + Q9M_PROCDESC_PARENT_OFF, d0);  // d3 is a zombie child of d0
        Q9M_SetU8(d3 + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ZOMBIE);

        Q9M_ProcExit(d0, 0);
        checkU32("C6: own zombie child (d3) released at exit (ParentDesc == 0)",
                 Q9M_GetU32(d3 + Q9M_PROCDESC_PARENT_OFF), 0);
        checkU32("C6: d3 lands in the free list (Q9M_PROCPOOL_FREE_ADDR == d3)",
                 Q9M_GetU32(Q9M_PROCPOOL_FREE_ADDR), d3);
    }

    // Case 7: the process block is released at Q$Exit already, the descriptor stays a zombie
    // until Q$Wait. The following reap must NOT release twice.
    {
        Q9_u32 childPid = 0;
        Q9_u16 exitStatus = 0;
        Q9_u16 error = 0;

        resetPool(pool, poolBase);
        g_freeMemCalls = 0;
        Q9M_SetU32(d1 + Q9M_PROCDESC_PARENT_OFF, d0);
        Q9M_SetU32(d1 + Q9M_PROCDESC_ALLOCBASE_OFF, 0xA000UL);
        Q9M_SetU32(d1 + Q9M_PROCDESC_ALLOCSIZE_OFF, 0x400UL);
        Q9M_SetU8(d0 + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ACTIVE);

        Q9M_ProcExit(d1, 12);
        checkU32("C7: Q$Exit releases the process block once at once", (Q9_u32)g_freeMemCalls, 1);
        checkU32("C7: release with the right base", g_freeMemLastAddr, 0xA000UL);
        checkU32("C7: release with the right size", g_freeMemLastSize, 0x400UL);
        checkU32("C7: AllocBase cleared after the release",
                 Q9M_GetU32(d1 + Q9M_PROCDESC_ALLOCBASE_OFF), 0);
        checkU32("C7: zombie reap finds the child", (Q9_u32)Q9M_ProcWaitTryReap(d0, &childPid, &exitStatus, &error), 1);
        checkU32("C7: zombie reap does not release the same block twice", (Q9_u32)g_freeMemCalls, 1);
    }

    // Case R: Q9M_ProcReleasePaths must not take an entry marked as manager owned (bit 15) as a
    // native pool index.
    {
        static unsigned char bigDesc[0x200];
        static unsigned char pool[2 * 256];
        Q9_u32 desc = (Q9_u32)(unsigned long)bigDesc;
        Q9_u32 poolAddr = (Q9_u32)(unsigned long)pool;
        memset(bigDesc, 0, sizeof(bigDesc));
        memset(pool, 0, sizeof(pool));
        Q9M_SetU32(Q9M_PATHPOOL_BASE_ADDR, poolAddr);
        Q9M_SetU16(poolAddr + Q9M_PATHDESC_REF_OFF, 2);  // native descriptor 3: 2 references
        Q9M_SetU16(desc + Q9M_PROCDESC_PATH_OFF + 4UL * 2UL, 3);  // path[4] = native 3
        Q9M_SetU16(desc + Q9M_PROCDESC_PATH_OFF + 5UL * 2UL, 0x8001);  // path[5] = manager path 1
        Q9M_ProcReleasePaths(desc);
        checkU32("R: native entry cleared", Q9M_GetU16(desc + Q9M_PROCDESC_PATH_OFF + 4UL * 2UL), 0);
        checkU32("R: native descriptor 2 -> 1 reference", Q9M_GetU16(poolAddr + Q9M_PATHDESC_REF_OFF), 1);
        checkU32("R: manager entry cleared", Q9M_GetU16(desc + Q9M_PROCDESC_PATH_OFF + 5UL * 2UL), 0);
        checkU32("R: second pool descriptor untouched", Q9M_GetU16(poolAddr + 256UL + Q9M_PATHDESC_REF_OFF), 0);
    }

    // Case R2: manager entry with surplus count (copied by Q$Fork): the process end lowers it;
    // without surplus the count stays 0 (no underflow).
    {
        static unsigned char bigDesc2[0x200];
        Q9_u32 desc2 = (Q9_u32)(unsigned long)bigDesc2;
        memset(bigDesc2, 0, sizeof(bigDesc2));
        memset(g_fakeMgrRefs, 0, sizeof(g_fakeMgrRefs));
        g_fakeMgrRefs[1] = 2;  // path 1: two copied co-users
        Q9M_SetU16(desc2 + Q9M_PROCDESC_PATH_OFF + 0UL * 2UL, 0x8001);
        Q9M_SetU16(desc2 + Q9M_PROCDESC_PATH_OFF + 1UL * 2UL, 0x8003);  // path 3: no surplus
        Q9M_ProcReleasePaths(desc2);
        checkU32("R2: surplus of path 1 lowered by 1", g_fakeMgrRefs[1], 1);
        checkU32("R2: path 3 without surplus stays 0 (no underflow)", g_fakeMgrRefs[3], 0);
        checkU32("R2: entries cleared", Q9M_GetU16(desc2 + Q9M_PROCDESC_PATH_OFF), 0);
    }

    // Case D1: Q$Exit of a debug child (Q$DFork). The child stays (state w, resources untouched),
    // the debugger goes on with carry, D1.w = $E4 and D0.l = executed instructions. Q$DExit then
    // releases everything.
    {
        Q9_u32 next;
        static unsigned char parentFrame[80];

        resetPool(pool, poolBase);
        memset(parentFrame, 0, sizeof(parentFrame));
        Q9M_SetU16((Q9_u32)(unsigned long)parentFrame + 60UL, 0x0004);  // debugger SR: Z set, carry clear
        Q9M_SetU32(d1 + Q9M_PROCDESC_PARENT_OFF, d2);
        Q9M_SetU32(d1 + Q9M_PROCDESC_DBGPAR_OFF, d2);  // d1 is the debug child of d2
        Q9M_SetU32(d1 + Q9M_PROCDESC_DBGTOTAL_OFF, 7);
        Q9M_SetU32(d1 + Q9M_PROCDESC_MODHDR_OFF, 0x7770UL);
        Q9M_SetU32(d1 + Q9M_PROCDESC_ALLOCBASE_OFF, 0x9000UL);
        Q9M_SetU32(d1 + Q9M_PROCDESC_ALLOCSIZE_OFF, 0x200UL);
        Q9M_SetU8(d2 + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_WAITING);  // the debugger waits in Q$DExec
        Q9M_SetU32(d2 + Q9M_PROCDESC_SAVEDSP_OFF, (Q9_u32)(unsigned long)parentFrame);
        g_modDirUnlinkCalls = 0; g_freeMemCalls = 0; g_waitQRemoveCalls = 0; g_schedInsertCalls = 0;
        g_schedFirstPickReturn = d3;

        next = Q9M_ProcExit(d1, 5);
        checkU32("D1: result == result of Q9M_SchedFirstPick()", next, d3);
        checkU32("D1: debugger D0.l = executed instructions (7)", getBE32((Q9_u32)(unsigned long)parentFrame + 0), 7);
        checkU32("D1: debugger D1 = $E4 (process aborted)", getBE32((Q9_u32)(unsigned long)parentFrame + 4), 0xE4);
        checkU32("D1: carry set in the debugger's saved SR",
                 (Q9_u32)(Q9M_GetU16((Q9_u32)(unsigned long)parentFrame + 60UL) & 1U), 1);
        checkU32("D1: other SR bits of the debugger unchanged", (Q9_u32)(Q9M_GetU16((Q9_u32)(unsigned long)parentFrame + 60UL) & 0xFFFEU), 4);
        checkU32("D1: debugger back to 'a'", (Q9_u32)Q9M_GetU8(d2 + Q9M_PROCDESC_STATE_OFF), (Q9_u32)'a');
        checkU32("D1: debugger taken out of the wait queue", g_waitQRemoveLastDesc, d2);
        checkU32("D1: debugger into the ready queue", g_schedInsertLastDesc, d2);
        checkU32("D1: child stays (state w)", (Q9_u32)Q9M_GetU8(d1 + Q9M_PROCDESC_STATE_OFF), (Q9_u32)'w');
        checkU32("D1: child keeps its debugger entry", Q9M_GetU32(d1 + Q9M_PROCDESC_DBGPAR_OFF), d2);
        checkU32("D1: module link of the child NOT returned", (Q9_u32)g_modDirUnlinkCalls, 0);
        checkU32("D1: memory of the child NOT released", (Q9_u32)g_freeMemCalls, 0);
        checkU32("D1: child NOT in the free list", (Q9_u32)(Q9M_GetU32(Q9M_PROCPOOL_FREE_ADDR) == d1), 0);
        checkU32("D1: exit status of the child stored", (Q9_u32)Q9M_GetU16(d1 + Q9M_PROCDESC_EXITSTATUS_OFF), 5);

        // Q$DExit: the debugger is the caller
        Q9M_SetU32(Q9_D_PROC, d2);
        {
            Q9_u16 err = 0;
            checkU32("D1: Q$DExit on the ended child succeeds", (Q9_u32)Q9M_ProcDebugExit(2 /* PID: d1 = second slot */, &err), 1);
        }
        checkU32("D1: Q$DExit returns the module link (exactly one unlink)", (Q9_u32)g_modDirUnlinkCalls, 1);
        checkU32("D1: ... the one of the child", g_modDirUnlinkLastHdr, 0x7770UL);
        checkU32("D1: Q$DExit releases the memory of the child", g_freeMemLastAddr, 0x9000UL);
        checkU32("D1: child now in the free list", Q9M_GetU32(Q9M_PROCPOOL_FREE_ADDR), d1);
        checkU32("D1: debug entry of the free slot cleared", Q9M_GetU32(d1 + Q9M_PROCDESC_DBGPAR_OFF), 0);
    }

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
