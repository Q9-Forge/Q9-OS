//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_ssvc.c
//
// Description:  Host test of q9m68k_ssvc.c (Q$SSvc). The dispatch table pointers are redirected to
//               test buffers before the include.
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
// 26-11-27| 0.11| System-state manager table ($80xx entries, plain entry as fallback)      | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <string.h>

static unsigned char g_fakeGlobals[0x40];  // only the SYSDIS/USRDIS pointer fields
static unsigned char g_sysdis[0x800];  // $800 bytes each, as on the target
static unsigned char g_usrdis[0x800];

// Marker table "registered externally by Q$SSvc": a fixed address on the target, a buffer here.
static unsigned char g_ssvcExternal[256];
#define Q9M_SSVC_EXTERNAL_BASE ((unsigned long)g_ssvcExternal)
#define Q9M_SSVC_IOPEN_ROUTINE_ADDR ((unsigned long)(g_fakeGlobals + 0x10))
#define Q9M_SSVC_IREAD_ROUTINE_ADDR ((unsigned long)(g_fakeGlobals + 0x18))
#define Q9M_SSVC_ICLOSE_ROUTINE_ADDR ((unsigned long)(g_fakeGlobals + 0x20))
// Manager routine table $80..$92; Q9M_SetU32 stores 8 bytes per 4-byte entry on this host,
// hence the reserve at the end.
static unsigned char g_mgrTable[19 * 4 + 8];
#define Q9M_SSVC_MGR_TABLE_ADDR ((unsigned long)g_mgrTable)
static unsigned char g_mgrSysTable[19 * 4 + 8];
#define Q9M_SSVC_MGR_SYS_TABLE_ADDR ((unsigned long)g_mgrSysTable)

#define Q9_D_SYSDIS ((unsigned long)(g_fakeGlobals + 0x000))
#define Q9_D_USRDIS ((unsigned long)(g_fakeGlobals + 0x008))

#include "q9m68k_ssvc.c"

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
        printf("[OK]   %-70s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-70s = %lu (expected %lu)\n", label, (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

// Writes a big-endian code word / offset word pair at addr.
//-------------------------------------------------------------------------------------------------
// Function:     putEntry
// Description:  Writes a table entry.
// Parameter:    Q9_u32 addr
//               Q9_u16 codeword
//               Q9_u16 offsetword
// Return:       void
//-------------------------------------------------------------------------------------------------
static void putEntry(Q9_u32 addr, Q9_u16 codeword, Q9_u16 offsetword)
{
    unsigned char *p = (unsigned char *)addr;
    p[0] = (unsigned char)(codeword >> 8);
    p[1] = (unsigned char)codeword;
    p[2] = (unsigned char)(offsetword >> 8);
    p[3] = (unsigned char)offsetword;
}

//-------------------------------------------------------------------------------------------------
// Function:     putEnd
// Description:  Writes the end mark.
// Parameter:    Q9_u32 addr
// Return:       void
//-------------------------------------------------------------------------------------------------
static void putEnd(Q9_u32 addr)
{
    unsigned char *p = (unsigned char *)addr;
    p[0] = 0xFF;
    p[1] = 0xFF;
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    static unsigned char table[64];
    Q9_u32 tableBase = (Q9_u32)(unsigned long)table;
    Q9_u32 sysdisBase = (Q9_u32)(unsigned long)g_sysdis;
    Q9_u32 usrdisBase = (Q9_u32)(unsigned long)g_usrdis;
    Q9_u32 dataPtr = 0xDEADBEEFUL;
    // Small fixed offsets instead of host pointer differences (those may exceed 16 bits).
    // Q9M_ProcSSvc never dereferences the routine address; only the arithmetic
    // (entry address + offset + 4) is checked.
    Q9_u32 entryAddrA, entryAddrB;
    Q9_u32 routineA;

    Q9_u32 usrdisSlot7Before;

    memset(g_fakeGlobals, 0, sizeof(g_fakeGlobals));
    memset(g_sysdis, 0xCC, sizeof(g_sysdis));
    memset(g_usrdis, 0xCC, sizeof(g_usrdis));
    memset(table, 0xCC, sizeof(table));

    Q9M_SetU32(Q9_D_SYSDIS, sysdisBase);
    Q9M_SetU32(Q9_D_USRDIS, usrdisBase);

    // Snapshot for the "stays unchanged" compare below (a literal or a neighbour slot would both
    // suffer from the 8-byte stores on this host).
    usrdisSlot7Before = Q9M_GetU32(usrdisBase + 7UL * 4UL);

    // Case 1: normal entry (code 5, no system bit): goes into BOTH tables. Offset +100,
    // routine = entry address + offset + 4.
    entryAddrA = tableBase;
    routineA = entryAddrA + 100UL + 4UL;
    putEntry(entryAddrA, 5, 100);

    // Case 2 (system bit, code 7): system table only. Negative offset (-50) checks the sign
    // extension; the expected value is computed below.
    entryAddrB = tableBase + 4UL;
    putEntry(entryAddrB, (Q9_u16)(0x8000U | 7U), (Q9_u16)(unsigned short)(-50));

    putEnd(entryAddrB + 4UL);

    Q9M_ProcSSvc(tableBase, dataPtr);

    checkU32("C1: code 5 (no system bit): system table primary == routine A",
             Q9M_GetU32(sysdisBase + 5UL * 4UL), routineA);
    checkU32("C1: code 5: system table secondary == dataPtr",
             Q9M_GetU32(sysdisBase + 0x400UL + 5UL * 4UL), dataPtr);
    checkU32("C1: code 5: user table primary == routine A (there too)",
             Q9M_GetU32(usrdisBase + 5UL * 4UL), routineA);
    checkU32("C1: code 5: user table secondary == dataPtr",
             Q9M_GetU32(usrdisBase + 0x400UL + 5UL * 4UL), dataPtr);

    // Q9_u32 has 8 bytes on this host: the sign extension fills only bits 16..31 (right for the
    // 32-bit target) and the host adds it in 64 bits, so the expected value is computed the same
    // way instead of a plain "-50".
    {
        Q9_u32 hostSignExt = 0xFFFF0000UL | (Q9_u32)(unsigned short)(-50);
        Q9_u32 expectedRoutineB = entryAddrB + hostSignExt + 4UL;
        checkU32("C2: code 7 (system bit): system table primary == routine B",
                 Q9M_GetU32(sysdisBase + 7UL * 4UL), expectedRoutineB);
    }
    checkU32("C2: code 7: user table primary stays UNCHANGED (system table only)",
             Q9M_GetU32(usrdisBase + 7UL * 4UL), usrdisSlot7Before);

    // Case 2b: a resident module must not replace a kernel owned service (Q$Link: the I/O
    // manager's table must never redirect it).
    {
        static unsigned char kernelTable[8];
        Q9_u32 kernelHandler = 0x12345678UL;

        putEntry((Q9_u32)(unsigned long)kernelTable, 0, 100);
        putEnd((Q9_u32)(unsigned long)kernelTable + 4UL);
        memset(g_ssvcExternal, 0, sizeof(g_ssvcExternal));
        Q9M_SetU32(sysdisBase + 0UL * 4UL, kernelHandler);
        Q9M_SetU32(usrdisBase + 0UL * 4UL, kernelHandler);
        Q9M_ProcSSvc((Q9_u32)(unsigned long)kernelTable, dataPtr);
        checkU32("C2b: Q$Link stays on the kernel handler in the system table",
                 Q9M_GetU32(sysdisBase), kernelHandler);
        checkU32("C2b: Q$Link stays on the kernel handler in the user table",
                 Q9M_GetU32(usrdisBase), kernelHandler);
        checkU32("C2b: Q$Link is not marked as external service",
                 g_ssvcExternal[0], 0);
    }

    // Case 2c: Q$Panic can be replaced by a system extension: both tables and the external
    // marker then point to the supplied routine.
    {
        static unsigned char panicTable[8];
        Q9_u32 panicTableBase = (Q9_u32)(unsigned long)panicTable;
        Q9_u32 panicRoutine = panicTableBase + 100UL + 4UL;

        putEntry(panicTableBase, 0x5E, 100);
        putEnd(panicTableBase + 4UL);
        memset(g_ssvcExternal, 0, sizeof(g_ssvcExternal));
        Q9M_ProcSSvc(panicTableBase, dataPtr);
        checkU32("C2c: Q$Panic override registered in the system table",
                 Q9M_GetU32(sysdisBase + 0x5EUL * 4UL), panicRoutine);
        checkU32("C2c: Q$Panic override registered in the user table",
                 Q9M_GetU32(usrdisBase + 0x5EUL * 4UL), panicRoutine);
        checkU32("C2c: Q$Panic is marked as external service",
                 g_ssvcExternal[0x5E], 1);
    }

    // Kernel owned Q$Open/Read/Close stay native slots, but the manager's routine and service A3
    // value are kept separately.
    {
        static unsigned char ioTable[16];
        Q9_u32 ioBase = (Q9_u32)(unsigned long)ioTable;
        Q9_u32 openRoutine = ioBase + 100UL + 4UL;
        Q9_u32 readRoutine = ioBase + 104UL + 8UL;
        Q9_u32 closeRoutine = ioBase + 108UL + 12UL;
        Q9_u32 kernelOpen = 0x10101010UL;
        Q9_u32 kernelRead = 0x20202020UL;
        Q9_u32 kernelClose = 0x30303030UL;

        memset(ioTable, 0, sizeof(ioTable));
        putEntry(ioBase, 0x84U, 100U);
        putEntry(ioBase + 4UL, 0x89U, 104U);
        putEntry(ioBase + 8UL, 0x8FU, 108U);
        putEnd(ioBase + 12UL);
        Q9M_SetU32(usrdisBase + 0x84UL * 4UL, kernelOpen);
        Q9M_SetU32(usrdisBase + 0x89UL * 4UL, kernelRead);
        Q9M_SetU32(usrdisBase + 0x8FUL * 4UL, kernelClose);
        Q9M_ProcSSvc(ioBase, dataPtr);

        checkU32("C2d: manager Q$Open routine", Q9M_GetU32(Q9M_SSVC_IOPEN_ROUTINE_ADDR), openRoutine);
        checkU32("C2d: manager Q$Read routine", Q9M_GetU32(Q9M_SSVC_IREAD_ROUTINE_ADDR), readRoutine);
        checkU32("C2d: manager Q$Close routine", Q9M_GetU32(Q9M_SSVC_ICLOSE_ROUTINE_ADDR), closeRoutine);
        checkU32("C2d: native Q$Read dispatch remains installed", Q9M_GetU32(usrdisBase + 0x89UL * 4UL), kernelRead);
        checkU32("C2d: manager Q$Read service data retained", Q9M_GetU32(usrdisBase + 0x400UL + 0x89UL * 4UL), dataPtr);
        checkU32("C2d: native Q$Close dispatch remains installed", Q9M_GetU32(usrdisBase + 0x8FUL * 4UL), kernelClose);
        checkU32("C2d: manager Q$Close service data retained", Q9M_GetU32(usrdisBase + 0x400UL + 0x8FUL * 4UL), dataPtr);
    }

    // C2e: the manager table lists every I/O code twice, first the user state entry ($0084...)
    // and later the system state entry ($8084...), which is only the inner half (no path table
    // translation). The manager cells must keep the USER state routines; the system-state table
    // gets the $80xx routines.
    {
        static unsigned char ioTable2[28];
        Q9_u32 b = (Q9_u32)(unsigned long)ioTable2;
        Q9_u32 userOpen  = b +  0UL + 200UL + 4UL;
        Q9_u32 userRead  = b +  4UL + 204UL + 4UL;
        Q9_u32 userClose = b +  8UL + 208UL + 4UL;

        memset(ioTable2, 0, sizeof(ioTable2));
        putEntry(b,         0x0084U, 200U);
        putEntry(b +  4UL,  0x0089U, 204U);
        putEntry(b +  8UL,  0x008FU, 208U);
        putEntry(b + 12UL,  0x8084U, 300U);
        putEntry(b + 16UL,  0x8089U, 304U);
        putEntry(b + 20UL,  0x808FU, 308U);
        putEnd(b + 24UL);
        Q9M_ProcSSvc(b, dataPtr);

        checkU32("C2e: Q$Open cell keeps the user state routine", Q9M_GetU32(Q9M_SSVC_IOPEN_ROUTINE_ADDR), userOpen);
        checkU32("C2e: Q$Read cell keeps the user state routine", Q9M_GetU32(Q9M_SSVC_IREAD_ROUTINE_ADDR), userRead);
        checkU32("C2e: Q$Close cell keeps the user state routine", Q9M_GetU32(Q9M_SSVC_ICLOSE_ROUTINE_ADDR), userClose);
        checkU32("C2e: table[$84] = user Q$Open", Q9M_GetU32(Q9M_SSVC_MGR_TABLE_ADDR + 0x04UL * 4UL), userOpen);
        checkU32("C2e: table[$89] = user Q$Read", Q9M_GetU32(Q9M_SSVC_MGR_TABLE_ADDR + 0x09UL * 4UL), userRead);
        checkU32("C2e: table[$8F] = user Q$Close", Q9M_GetU32(Q9M_SSVC_MGR_TABLE_ADDR + 0x0FUL * 4UL), userClose);
        checkU32("C2e: system table[$84] = system Q$Open",
                 Q9M_GetU32(Q9M_SSVC_MGR_SYS_TABLE_ADDR + 0x04UL * 4UL), b + 12UL + 300UL + 4UL);
        checkU32("C2e: system table[$89] = system Q$Read",
                 Q9M_GetU32(Q9M_SSVC_MGR_SYS_TABLE_ADDR + 0x09UL * 4UL), b + 16UL + 304UL + 4UL);
        checkU32("C2e: system table[$8F] = system Q$Close",
                 Q9M_GetU32(Q9M_SSVC_MGR_SYS_TABLE_ADDR + 0x0FUL * 4UL), b + 20UL + 308UL + 4UL);
    }

    // C2f: a service listed only once ($92) serves both states; a later plain entry does not
    // replace a system-state routine installed before it.
    {
        static unsigned char ioTable3[16];
        Q9_u32 b = (Q9_u32)(unsigned long)ioTable3;

        memset(g_mgrSysTable, 0, sizeof(g_mgrSysTable));
        putEntry(b,        0x0092U, 100U);
        putEntry(b + 4UL,  0x808DU, 200U);
        putEntry(b + 8UL,  0x008DU, 300U);
        putEnd(b + 12UL);
        Q9M_ProcSSvc(b, dataPtr);
        checkU32("C2f: system table[$92] = plain entry",
                 Q9M_GetU32(Q9M_SSVC_MGR_SYS_TABLE_ADDR + 0x12UL * 4UL), b + 100UL + 4UL);
        checkU32("C2f: system table[$8D] keeps the $808D routine",
                 Q9M_GetU32(Q9M_SSVC_MGR_SYS_TABLE_ADDR + 0x0DUL * 4UL), b + 4UL + 200UL + 4UL);
        checkU32("C2f: user table[$8D] = plain entry",
                 Q9M_GetU32(Q9M_SSVC_MGR_TABLE_ADDR + 0x0DUL * 4UL), b + 8UL + 300UL + 4UL);
        checkU32("C2f: system data pointer for $8D",
                 Q9M_GetU32(sysdisBase + 0x400UL + 0x8DUL * 4UL), dataPtr);
    }

    // Case 3: empty table (end at once) changes nothing; compared with a copy read before.
    {
        static unsigned char emptyTable[4];
        Q9_u32 before;

        putEnd((Q9_u32)(unsigned long)emptyTable);
        memset(g_sysdis, 0xAA, sizeof(g_sysdis));
        before = Q9M_GetU32(sysdisBase);

        Q9M_ProcSSvc((Q9_u32)(unsigned long)emptyTable, dataPtr);
        checkU32("C3: empty table leaves the system table start unchanged",
                 Q9M_GetU32(sysdisBase), before);
    }

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
