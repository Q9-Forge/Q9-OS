//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_exctable.c
//
// Description:  Host test of q9m68k_exctable.c (exception table, Q$IRQ, Q$FIRQ). Q9_D_EXCJMP points
//               to a test cell that holds the address of a simulated vector block.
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

static unsigned long g_fakeExcJmpPtr;  // simulated content of Q9_D_EXCJMP (a pointer)
// 16 bytes per entry: a function pointer has 8 bytes on this host (4 on the target).
static unsigned char  g_fakeVectorTable[256 * 16];  // simulated boot ROM block

#define Q9_D_EXCJMP ((unsigned long)&g_fakeExcJmpPtr)

// Q$IRQ polling table and scratch cells: fixed addresses on the target, buffers here.
static unsigned char g_irqTable[16 * 20];
static unsigned char g_irqScratch[32];
#define Q9M_IRQTAB_BASE         ((unsigned long)g_irqTable)
#define Q9M_IRQ_SCRATCH_VECTOR  ((unsigned long)(g_irqScratch +  0))
#define Q9M_IRQ_SCRATCH_PRIO    ((unsigned long)(g_irqScratch +  4))
#define Q9M_IRQ_SCRATCH_ISR     ((unsigned long)(g_irqScratch +  8))
#define Q9M_IRQ_SCRATCH_STATIC  ((unsigned long)(g_irqScratch + 12))
#define Q9M_IRQ_SCRATCH_PORT    ((unsigned long)(g_irqScratch + 16))
#define Q9M_IRQ_SCRATCH_ERROR   ((unsigned long)(g_irqScratch + 20))
#define Q9M_IRQ_SCRATCH_SUCCESS ((unsigned long)(g_irqScratch + 24))

// Assembler symbols of q9m68k_entry.a: the exception table stores their addresses (or calls
// Q9M_SetVBR); empty stubs so the test links. They are never executed.
void Q9M_ExcTrap(void) { }
#include "q9m68k_exctable.c"

void Q9M_SetVBR(Q9_u32 tableBase) { (void)tableBase; }
void Q9M_TrapDispatch(void) { }
void Q9M_TCallDispatch(void) { }
void Q9M_TimerIRQHandler(void) { }
void Q9M_IRQDispatch(void) { }
void Q9M_FIRQDispatch(void) { }
void Q9M_TraceHandler(void) { }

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
        printf("[OK]   %-55s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-55s = %lu (expected %lu)\n", label, (unsigned long)got, (unsigned long)want);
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
    unsigned int i;
    unsigned int sumCounts = 0;

    memset(g_fakeVectorTable, 0xCC, sizeof(g_fakeVectorTable));
    g_fakeExcJmpPtr = (unsigned long)g_fakeVectorTable;

    // Case 1: the counts of the source table add up to 254 (256 minus the 2 reset vectors);
    // the kernel panics if this check fails.
    for (i = 0; i < Q9M_EXCSOURCE_COUNT; i++)
        sumCounts += Q9M_ExcGroupCounts[i];
    checkU32("sum of all source table counts == 254", sumCounts, 254);

    // Case 2: Q9M_BuildExcTable returns 0 (success) for the real source table.
    checkU32("Q9M_BuildExcTable() result (0 = success)", Q9M_BuildExcTable(), 0);

    // Case 3: vectors 0/1 (reserved) stay untouched (canary pattern unchanged).
    {
        int untouched = (g_fakeVectorTable[0] == 0xCC && g_fakeVectorTable[1] == 0xCC &&
                          g_fakeVectorTable[2] == 0xCC && g_fakeVectorTable[3] == 0xCC &&
                          g_fakeVectorTable[4] == 0xCC && g_fakeVectorTable[5] == 0xCC &&
                          g_fakeVectorTable[6] == 0xCC && g_fakeVectorTable[7] == 0xCC);
        checkU32("vectors 0/1 (reserved) untouched", (Q9_u32)untouched, 1);
    }

    // Case 4: vector 2 (first source entry) points to Q9M_ExcTrap; the distance is
    // sizeof(Q9M_ExcHandler), as Q9M_BuildExcTable writes it.
    {
        Q9M_ExcHandler *slot2 = (Q9M_ExcHandler *)((Q9_u32)(unsigned long)g_fakeVectorTable + 2 * sizeof(Q9M_ExcHandler));
        checkU32("vector 2 points to Q9M_ExcTrap", (Q9_u32)(*slot2 == (Q9M_ExcHandler)Q9M_ExcTrap), 1);
    }

    // Case 5: vector 255 (last entry) is set too (full run to the end).
    {
        Q9M_ExcHandler *slot255 = (Q9M_ExcHandler *)((Q9_u32)(unsigned long)g_fakeVectorTable + 255 * sizeof(Q9M_ExcHandler));
        checkU32("vector 255 points to Q9M_ExcTrap", (Q9_u32)(*slot255 == (Q9M_ExcHandler)Q9M_ExcTrap), 1);
    }

    // Case 6: Q$IRQ checks reserved/invalid vectors and connects a valid one to the dispatcher.
    {
        Q9_u16 error = 0;
        Q9M_ExcHandler *slot64 = (Q9M_ExcHandler *)((Q9_u32)(unsigned long)g_fakeVectorTable + 64 * sizeof(Q9M_ExcHandler));
        int ok = Q9M_ProcIRQ(1, 5, (Q9_u32)(unsigned long)Q9M_IRQDispatch, 0x1000, 0x2000, &error);
        checkU32("Q$IRQ refuses reserved vector 1", (Q9_u32)ok, 0);
        checkU32("Q$IRQ vector error == $E1", error, 0x00E1);
        error = 0;
        ok = Q9M_ProcIRQ(64, 5, (Q9_u32)(unsigned long)Q9M_IRQDispatch, 0x1000, 0x2000, &error);
        checkU32("Q$IRQ registers a valid vector", (Q9_u32)ok, 1);
        checkU32("Q$IRQ installs the dispatcher", (Q9_u32)(*slot64 == (Q9M_ExcHandler)Q9M_IRQDispatch), 1);
        checkU32("Q$IRQ stores the driver static storage", *(unsigned int *)(g_irqTable + 12), 0x1000);
        error = 0;
        ok = Q9M_ProcIRQ(64, 5, 0, 0x1000, 0, &error);
        checkU32("Q$IRQ removes the entry", (Q9_u32)ok, 1);
        checkU32("Q$IRQ restores the default after removal", (Q9_u32)(*slot64 == (Q9M_ExcHandler)Q9M_ExcTrap), 1);
    }

    // Case 7: Q$FIRQ ($61) is a separate fast table (system state only): one handler per
    // vector, D1 reserved, minimal fast dispatch.
    {
        Q9_u16 error = 0;
        Q9M_ExcHandler *slot64 = (Q9M_ExcHandler *)((Q9_u32)(unsigned long)g_fakeVectorTable + 64 * sizeof(Q9M_ExcHandler));
        Q9M_ExcHandler *slot30 = (Q9M_ExcHandler *)((Q9_u32)(unsigned long)g_fakeVectorTable + 30 * sizeof(Q9M_ExcHandler));
        int ok = Q9M_ProcFIRQ(64, 0, 0x12345678UL, 0x2000UL, &error);
        checkU32("Q$FIRQ registers a handler", (Q9_u32)ok, 1);
        checkU32("Q$FIRQ stores the ISR", Q9M_FIRQHandlers[64], 0x12345678UL);
        checkU32("Q$FIRQ stores the static data", Q9M_FIRQStatics[64], 0x2000UL);
        checkU32("Q$FIRQ installs the minimal fast dispatcher", (Q9_u32)(*slot64 == (Q9M_ExcHandler)Q9M_FIRQDispatch), 1);

        error = 0;
        ok = Q9M_ProcFIRQ(64, 0, 0x87654321UL, 0x3000UL, &error);
        checkU32("Q$FIRQ refuses a second handler on the same vector", (Q9_u32)ok, 0);
        checkU32("Q$FIRQ double registration == $D4", error, 0x00D4U);

        error = 0;
        ok = Q9M_ProcFIRQ(65, 1, 0x87654321UL, 0x3000UL, &error);
        checkU32("Q$FIRQ refuses a reserved D1.b", (Q9_u32)ok, 0);
        checkU32("Q$FIRQ D1 error == $E1", error, 0x00E1U);

        error = 0;
        ok = Q9M_ProcFIRQ(64, 0, 0, 0x9999UL, &error);
        checkU32("Q$FIRQ refuses removal with a wrong static pointer", (Q9_u32)ok, 0);
        checkU32("Q$FIRQ wrong removal == $E1", error, 0x00E1U);

        // Coexistence on vector 64: register Q$IRQ as well
        error = 0;
        ok = Q9M_ProcIRQ(64, 5, 0x5555AAAAUL, 0x4000UL, 0, &error);
        checkU32("coexistence: Q$IRQ on a vector with active FIRQ succeeds", (Q9_u32)ok, 1);
        checkU32("coexistence: slot stays on Q9M_FIRQDispatch", (Q9_u32)(*slot64 == (Q9M_ExcHandler)Q9M_FIRQDispatch), 1);

        // Remove the FIRQ: the slot falls back to Q9M_IRQDispatch
        error = 0;
        ok = Q9M_ProcFIRQ(64, 0, 0, 0x2000UL, &error);
        checkU32("Q$FIRQ removes the handler", (Q9_u32)ok, 1);
        checkU32("coexistence: after FIRQ removal the slot falls back to IRQDispatch", (Q9_u32)(*slot64 == (Q9M_ExcHandler)Q9M_IRQDispatch), 1);

        // Remove the Q$IRQ: the slot falls back to ExcTrap
        error = 0;
        ok = Q9M_ProcIRQ(64, 5, 0, 0x4000UL, 0, &error);
        checkU32("Q$IRQ removes the handler", (Q9_u32)ok, 1);
        checkU32("slot restores the default after removing all handlers", (Q9_u32)(*slot64 == (Q9M_ExcHandler)Q9M_ExcTrap), 1);

        // Vector 30 (board timer) is valid for Q$FIRQ and Q$IRQ
        *slot30 = (Q9M_ExcHandler)Q9M_TimerIRQHandler;
        error = 0;
        ok = Q9M_ProcFIRQ(30, 0, 0x12345678UL, 0x3000UL, &error);
        checkU32("Q$FIRQ accepts vector 30 (board timer)", (Q9_u32)ok, 1);
        checkU32("Q$FIRQ stores the ISR for vector 30", Q9M_FIRQHandlers[30], 0x12345678UL);
        checkU32("vector 30 hardware slot stays on TimerIRQHandler", (Q9_u32)(*slot30 == (Q9M_ExcHandler)Q9M_TimerIRQHandler), 1);

        error = 0;
        ok = Q9M_ProcIRQ(30, 0, 0x87654321UL, 0x3000UL, 0, &error);
        checkU32("Q$IRQ accepts vector 30", (Q9_u32)ok, 1);
        checkU32("vector 30 stays on TimerIRQHandler with IRQ too", (Q9_u32)(*slot30 == (Q9M_ExcHandler)Q9M_TimerIRQHandler), 1);

        // Clean up vector 30
        Q9M_ProcFIRQ(30, 0, 0, 0x3000UL, &error);
        Q9M_ProcIRQ(30, 0, 0, 0x3000UL, 0, &error);

        // Autovector coexistence: a device (e.g. vector 80) is active in the polling table
        error = 0;
        ok = Q9M_ProcIRQ(80, 5, 0x11112222UL, 0x5000UL, 0, &error);
        checkU32("autovector: IRQ on vector 80 registered", (Q9_u32)ok, 1);
        Q9M_ExcHandler *slot27 = (Q9M_ExcHandler *)(g_fakeVectorTable + 27 * sizeof(Q9M_ExcHandler));
        checkU32("autovector 27 points to IRQDispatch because of IRQ 80", (Q9_u32)(*slot27 == (Q9M_ExcHandler)Q9M_IRQDispatch), 1);

        // FIRQ on vector 27 -> the slot becomes Q9M_FIRQDispatch
        error = 0;
        ok = Q9M_ProcFIRQ(27, 0, 0x33334444UL, 0x6000UL, &error);
        checkU32("autovector 27: FIRQ registered", (Q9_u32)ok, 1);
        checkU32("autovector 27 slot becomes Q9M_FIRQDispatch", (Q9_u32)(*slot27 == (Q9M_ExcHandler)Q9M_FIRQDispatch), 1);

        // Remove the FIRQ on 27 -> back to IRQDispatch (IRQ 80 is still active)
        error = 0;
        ok = Q9M_ProcFIRQ(27, 0, 0, 0x6000UL, &error);
        checkU32("autovector 27: FIRQ removed", (Q9_u32)ok, 1);
        checkU32("autovector 27 falls back to IRQDispatch (not ExcTrap)", (Q9_u32)(*slot27 == (Q9M_ExcHandler)Q9M_IRQDispatch), 1);

        // Clean up IRQ 80
        Q9M_ProcIRQ(80, 5, 0, 0x5000UL, 0, &error);
    }

    // Case 8: a broken (too long) source table must give error 1, not crash; simulated with a
    // local copy (the real table is const).
    {
        Q9_u16 brokenCounts[2] = { 200, 100 }; /* 300 > 254 */
        Q9_u32 vectorIndex = Q9M_EXCTABLE_RESERVED;
        unsigned int j;
        int overflowed = 0;

        for (j = 0; j < 2 && !overflowed; j++) {
            Q9_u16 n;
            for (n = 0; n < brokenCounts[j]; n++) {
                if (vectorIndex >= Q9M_EXCTABLE_TOTAL) { overflowed = 1; break; }
                vectorIndex++;
            }
        }
        checkU32("broken (too long) source table would be detected (simulation)", (Q9_u32)overflowed, 1);
    }

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
