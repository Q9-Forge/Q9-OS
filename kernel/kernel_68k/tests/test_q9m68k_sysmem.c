//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_sysmem.c
//
// Description:  Host test of q9m68k_sysmem.c (Q$SRqMem, Q$SRtMem, Q$Trans). The arena functions are
//               counting stubs: only the branch and rounding logic of q9m68k_sysmem.c is checked
//               (the arena has its own test).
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

#define Q9M_SRQMEM_SCRATCH_SIZEIN  ((unsigned long)(g_fakeGlobals + 0x000))
#define Q9M_SRQMEM_SCRATCH_ADDR    ((unsigned long)(g_fakeGlobals + 0x010))
#define Q9M_SRQMEM_SCRATCH_SIZEOUT ((unsigned long)(g_fakeGlobals + 0x020))
#define Q9M_SRQMEM_SCRATCH_ERROR   ((unsigned long)(g_fakeGlobals + 0x030))
#define Q9M_SRQMEM_SCRATCH_SUCCESS ((unsigned long)(g_fakeGlobals + 0x040))
#define Q9M_SRTMEM_SCRATCH_ADDRIN  ((unsigned long)(g_fakeGlobals + 0x050))
#define Q9M_SRTMEM_SCRATCH_SIZEIN  ((unsigned long)(g_fakeGlobals + 0x060))
// Memory owner table (32 slots of 12 bytes + magic): redirected from the kernel address $1710.
#define Q9M_MEMOWNER_BASE          ((unsigned long)(g_fakeGlobals + 0x100))
// System globals read for owner tracking and the memory trace.
#define Q9_D_PROC                  ((unsigned long)(g_fakeGlobals + 0x300))
#define Q9_D_FREEMEM               ((unsigned long)(g_fakeGlobals + 0x310))
#define Q9M_TRANS_SCRATCH_SIZE     ((unsigned long)(g_fakeGlobals + 0x400))
#define Q9M_TRANS_SCRATCH_MODE     ((unsigned long)(g_fakeGlobals + 0x420))
#define Q9M_TRANS_SCRATCH_ADDR     ((unsigned long)(g_fakeGlobals + 0x440))

// Counting stubs ("unsigned long" = Q9_u32, which is defined only by the include below).
static unsigned long g_allocMemReturn = 0;
static unsigned long g_allocMemLastRequested = 0;
static int g_allocMemCalls = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AllocMem
// Description:  Stub: counts calls, returns a preset address.
// Parameter:    unsigned long requestedSize
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_AllocMem(unsigned long requestedSize)
{
    g_allocMemCalls++;
    g_allocMemLastRequested = requestedSize;
    return g_allocMemReturn;
}

static int g_freeMemCalls = 0;
static unsigned long g_freeMemLastAddr = 0;
static unsigned long g_freeMemLastSize = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_FreeMem
// Description:  Stub: counts calls and records the arguments.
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

static unsigned long g_allocLargestReturn = 0;
static unsigned long g_allocLargestOutSize = 0;
static int g_allocLargestCalls = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AllocLargest
// Description:  Stub: counts calls, returns a preset block.
// Parameter:    unsigned long *outSize
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_AllocLargest(unsigned long *outSize)
{
    g_allocLargestCalls++;
    *outSize = g_allocLargestOutSize;
    return g_allocLargestReturn;
}

// Memory trace stubs (diagnosis only).
void Q9M_MemTraceBeginCapture(void) {}
void Q9M_MemTraceEndCapture(void) {}
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MemTraceEmit
// Description:  Stub: ignores the trace event.
// Parameter:    unsigned long operation
//               unsigned long requested
//               unsigned long address
//               unsigned long size
//               unsigned long error
//               unsigned long freeHead
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_MemTraceEmit(unsigned long operation,
                      unsigned long requested,
                      unsigned long address,
                      unsigned long size,
                      unsigned long error,
                      unsigned long freeHead)
{
    (void)operation; (void)requested; (void)address;
    (void)size; (void)error; (void)freeHead;
}

#include "q9m68k_sysmem.c"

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

//-------------------------------------------------------------------------------------------------
// Function:     resetStubs
// Description:  Resets all stub counters and results.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void resetStubs(void)
{
    g_allocMemReturn = 0;
    g_allocMemLastRequested = 0;
    g_allocMemCalls = 0;
    g_freeMemCalls = 0;
    g_freeMemLastAddr = 0;
    g_freeMemLastSize = 0;
    g_allocLargestReturn = 0;
    g_allocLargestOutSize = 0;
    g_allocLargestCalls = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9_u32 outAddr, outSize;
    Q9_u16 outError;
    int reaped;

    memset(g_fakeGlobals, 0xCC, sizeof(g_fakeGlobals));

    // Case 1: normal request, success: the size is rounded up to 16 bytes; Q9M_AllocMem gets the
    // RAW size (it rounds itself).
    {
        resetStubs();
        g_allocMemReturn = 0x2000;

        reaped = Q9M_ProcSRqMem(17, &outAddr, &outSize, &outError);
        checkU32("C1: success (result 1)", (Q9_u32)reaped, 1);
        checkU32("C1: *outAddr == result of Q9M_AllocMem()", outAddr, 0x2000);
        checkU32("C1: *outSize == 32 (17 rounded up to 16 bytes)", outSize, 32);
        checkU32("C1: Q9M_AllocMem got the RAW request size (17)",
                 g_allocMemLastRequested, 17);
        checkU32("C1: Q9M_AllocLargest NOT called", (Q9_u32)g_allocLargestCalls, 0);
    }

    // Case 2: normal request, failure (arena used up): $CF.
    {
        resetStubs();
        g_allocMemReturn = 0;

        reaped = Q9M_ProcSRqMem(1000, &outAddr, &outSize, &outError);
        checkU32("C2: failure (result 0)", (Q9_u32)reaped, 0);
        checkU32("C2: *outError == $CF (memory full)", outError, 0x00CFU);
    }

    // Case 3: D0.l == -1: largest block path, success.
    {
        resetStubs();
        g_allocLargestReturn = 0x3000;
        g_allocLargestOutSize = 512;

        reaped = Q9M_ProcSRqMem(0xFFFFFFFFUL, &outAddr, &outSize, &outError);
        checkU32("C3: success (result 1)", (Q9_u32)reaped, 1);
        checkU32("C3: *outAddr == result of Q9M_AllocLargest()", outAddr, 0x3000);
        checkU32("C3: *outSize == real block size, not rounded again (512)", outSize, 512);
        checkU32("C3: Q9M_AllocLargest was called", (Q9_u32)g_allocLargestCalls, 1);
        checkU32("C3: Q9M_AllocMem NOT called (other path)", (Q9_u32)g_allocMemCalls, 0);
    }

    // Case 4: D0.l == -1 with an empty arena: $ED (no RAM), not $CF (see q9m68k_sysmem.c).
    {
        resetStubs();
        g_allocLargestReturn = 0;
        g_allocLargestOutSize = 0;

        reaped = Q9M_ProcSRqMem(0xFFFFFFFFUL, &outAddr, &outSize, &outError);
        checkU32("C4: failure (result 0)", (Q9_u32)reaped, 0);
        checkU32("C4: *outError == $ED (no RAM)", outError, 0x00EDU);
    }

    // Case 5: Q9M_ProcSRtMem passes on to Q9M_FreeMem with the same rounding as Q$SRqMem.
    {
        resetStubs();

        Q9M_ProcSRtMem(0x4000, 17);
        checkU32("C5: Q9M_FreeMem was called", (Q9_u32)g_freeMemCalls, 1);
        checkU32("C5: ... with the real address", g_freeMemLastAddr, 0x4000);
        checkU32("C5: ... with the rounded size (17 -> 32)", g_freeMemLastSize, 32);
    }

    // Case 6: Q9M_SysSRqMemImpl end to end through the scratch cells (success).
    {
        resetStubs();
        g_allocMemReturn = 0x5000;
        Q9M_SetU32(Q9M_SRQMEM_SCRATCH_SIZEIN, 16);

        Q9M_SysSRqMemImpl();
        checkU32("C6: success flag == 1", Q9M_GetU16(Q9M_SRQMEM_SCRATCH_SUCCESS), 1);
        checkU32("C6: scratch address == result of Q9M_AllocMem()",
                 Q9M_GetU32(Q9M_SRQMEM_SCRATCH_ADDR), 0x5000);
        checkU32("C6: scratch size == 16 (already aligned)",
                 Q9M_GetU32(Q9M_SRQMEM_SCRATCH_SIZEOUT), 16);
    }

    // Case 7: Q9M_SysSRqMemImpl end to end, failure.
    {
        resetStubs();
        g_allocMemReturn = 0;
        Q9M_SetU32(Q9M_SRQMEM_SCRATCH_SIZEIN, 99999);

        Q9M_SysSRqMemImpl();
        checkU32("C7: success flag == 0", Q9M_GetU16(Q9M_SRQMEM_SCRATCH_SUCCESS), 0);
        checkU32("C7: scratch error == $CF (memory full)",
                 Q9M_GetU16(Q9M_SRQMEM_SCRATCH_ERROR), 0x00CFU);
    }

    // Case 8: Q9M_SysSRtMemImpl end to end.
    {
        resetStubs();
        Q9M_SetU32(Q9M_SRTMEM_SCRATCH_ADDRIN, 0x6000);
        Q9M_SetU32(Q9M_SRTMEM_SCRATCH_SIZEIN, 64);

        Q9M_SysSRtMemImpl();
        checkU32("C8: Q9M_FreeMem was called", (Q9_u32)g_freeMemCalls, 1);
        checkU32("C8: ... with the real address from the scratch cell", g_freeMemLastAddr, 0x6000);
        checkU32("C8: ... with the (already aligned) size", g_freeMemLastSize, 64);
    }

    // Q$Trans (callcode $60): without a second bus the translation is the identity, both ways.
    {
        Q9_u32 size = 0x1000UL;
        Q9_u32 addr = 0x00123456UL;
        Q9_u16 err = 0xFFFF;

        printf("\n--- Q$Trans ---\n");
        checkU32("Q$Trans accepts direction 0 (local -> external)",
                 (Q9_u32)Q9M_ProcTrans(0, &size, &addr, &err), 1);
        checkU32("Q$Trans leaves the address unchanged", addr, 0x00123456UL);
        checkU32("Q$Trans leaves the size unchanged", size, 0x1000UL);
        checkU32("Q$Trans reports no error", (Q9_u32)err, 0);

        checkU32("Q$Trans accepts direction 1 (external -> local)",
                 (Q9_u32)Q9M_ProcTrans(1, &size, &addr, &err), 1);
        checkU32("the address stays the same there too", addr, 0x00123456UL);

        err = 0;
        checkU32("Q$Trans refuses an unknown direction",
                 (Q9_u32)Q9M_ProcTrans(2, &size, &addr, &err), 0);
        checkU32("Q$Trans reports $D2 for it", (Q9_u32)err, 0x00D2UL);

        Q9M_SetU32(Q9M_TRANS_SCRATCH_SIZE, 0x800UL);
        Q9M_SetU32(Q9M_TRANS_SCRATCH_MODE, 0UL);
        Q9M_SetU32(Q9M_TRANS_SCRATCH_ADDR, 0x00ABCDEFUL);
        Q9M_SysTransImpl();
        checkU32("Q$Trans bridge reports success", Q9M_GetU32(Q9M_TRANS_SCRATCH_MODE), 1);
        checkU32("Q$Trans bridge returns the address unchanged",
                 Q9M_GetU32(Q9M_TRANS_SCRATCH_ADDR), 0x00ABCDEFUL);
        checkU32("Q$Trans bridge returns the size unchanged",
                 Q9M_GetU32(Q9M_TRANS_SCRATCH_SIZE), 0x800UL);
    }

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
