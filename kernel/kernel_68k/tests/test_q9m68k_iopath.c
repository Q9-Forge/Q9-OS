//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_iopath.c
//
// Description:  Host test of q9m68k_iopath.c (native paths, Q$AllPD, Q$RetPD, Q$FindPD, Q$PrsNam,
//               Q$CmpNam). Pool addresses are redirected to test buffers before the include.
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

// Q$RetPD returns a descriptor to the pool. Its pointer comes from a 4-byte path table slot and
// cannot be dereferenced on a 64-bit host (the buffers are above 4 GB), so the pool return is
// caught here and only recorded.
static unsigned long g_freedDesc;
static int           g_freedCount;
//-------------------------------------------------------------------------------------------------
// Function:     testPathPoolFree
// Description:  Hook: records the returned descriptor.
// Parameter:    unsigned long desc
// Return:       void
//-------------------------------------------------------------------------------------------------
static void testPathPoolFree(unsigned long desc)
{
    g_freedDesc = desc;
    g_freedCount++;
}
#define Q9M_TEST_PATHPOOL_FREE_HOOK testPathPoolFree

static unsigned char g_pathPool[4 * 256];  // 4 slots of 256 bytes = path descriptor size, as real
static unsigned char g_poolGlobals[24];
static unsigned char g_findpdScratch[0xA0];  // base/free/current process pointers

#define Q9M_PATHPOOL_BASE_ADDR ((unsigned long)(g_poolGlobals + 0x00))
#define Q9M_PATHPOOL_FREE_ADDR ((unsigned long)(g_poolGlobals + 0x08))
#define Q9_D_PROC              ((unsigned long)(g_poolGlobals + 0x10))
#define Q9M_FINDPD_SCRATCH_NUM     ((unsigned long)(g_findpdScratch + 0x00))
#define Q9M_FINDPD_SCRATCH_DBT     ((unsigned long)(g_findpdScratch + 0x20))
#define Q9M_FINDPD_SCRATCH_DESC    ((unsigned long)(g_findpdScratch + 0x40))
#define Q9M_FINDPD_SCRATCH_ERROR   ((unsigned long)(g_findpdScratch + 0x60))
#define Q9M_FINDPD_SCRATCH_SUCCESS ((unsigned long)(g_findpdScratch + 0x80))

#include "q9m68k_iopath.c"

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

// Builds the free list by hand (normally Q9M_BuildFreeList in q9m68k_tables.c; kept separate
// here so this test does not depend on that file).
//-------------------------------------------------------------------------------------------------
// Function:     buildFreeList
// Description:  Links count slots into a free list.
// Parameter:    Q9_u32 base
//               Q9_u32 slotSize
//               Q9_u32 count
//               Q9_u32 freeHeadAddr
// Return:       void
//-------------------------------------------------------------------------------------------------
static void buildFreeList(Q9_u32 base, Q9_u32 slotSize, Q9_u32 count, Q9_u32 freeHeadAddr)
{
    Q9_u32 i;
    for (i = 0; i < count; i++) {
        Q9_u32 slot = base + i * slotSize;
        Q9_u32 next = (i + 1 < count) ? (base + (i + 1) * slotSize) : 0;
        Q9M_SetU32(slot, next);
    }
    Q9M_SetU32(freeHeadAddr, base);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9_u32 poolBase = (Q9_u32)(unsigned long)g_pathPool;
    static const char name1[] = "/term";
    static const char name2[] = "/dd/SYS/motd";
    static unsigned char name6[] = { 'e', 'c', 'h', (unsigned char)('o' | 0x80), 0 };
    Q9_u32 name1Addr = (Q9_u32)(unsigned long)name1;
    Q9_u32 name2Addr = (Q9_u32)(unsigned long)name2;
    Q9_u32 name6Addr = (Q9_u32)(unsigned long)name6;
    Q9_u32 past = 0;
    Q9_u32 num1, num2, num3, num4, num5;
    Q9_u32 nameStart;
    Q9_u16 nameLen, nameDelim, nameErr;
    Q9_u16 openErr;
    static unsigned char processDesc[0x200];
    static unsigned char processDesc2[0x200];

    memset(g_poolGlobals, 0, sizeof(g_poolGlobals));
    memset(g_pathPool, 0xCC, sizeof(g_pathPool));
    memset(processDesc, 0, sizeof(processDesc));
    memset(processDesc2, 0, sizeof(processDesc2));

    // The high-bit terminated name form is used by system modules on some load paths; it must
    // parse like the NUL form.
    checkU32("Q$PrsNam high-bit end succeeds",
             (Q9_u32)Q9M_ProcPrsNam(name6Addr, &nameStart, &past,
                                    &nameLen, &nameDelim, &nameErr), 1);
    checkU32("Q$PrsNam high-bit end length 4 (echo)",
             (Q9_u32)nameLen, 4);
    checkU32("Q$PrsNam high-bit end delimiter 0",
             (Q9_u32)nameDelim, 0);
    checkU32("Q$PrsNam high-bit end behind the character",
             nameStart, name6Addr + (Q9_u32)sizeof(name6) - 1U);

    Q9M_SetU32(Q9M_PATHPOOL_BASE_ADDR, poolBase);
    buildFreeList(poolBase, Q9M_PATHDESC_SIZE, 4, Q9M_PATHPOOL_FREE_ADDR);

    // Case 1: open "/term": first path number expected = 3 (slot 0, offset 3).
    num1 = Q9M_ProcIOpen(0, name1Addr, &past, &openErr);
    checkU32("C1: first path number == 3", num1, 3);
    checkU32("C1: past pointer behind the NUL byte",
             past, name1Addr + (Q9_u32)sizeof(name1));
    checkU32("Q$Open stores the path number in the descriptor",
             (Q9_u32)Q9M_ReadU16BE(poolBase + Q9M_PATHDESC_NUM_OFF), 3);
    checkU32("Q$Open stores the access mode: without it the I/O manager refuses every access",
             (Q9_u32)*(volatile unsigned char *)(unsigned long)(poolBase + Q9M_PATHDESC_MODE_OFF), 3);
    checkU32("Q$Open classifies /term as native console",
             (Q9_u32)Q9M_ReadU16BE(poolBase + Q9M_PATHDESC_KIND_OFF),
             Q9M_PATH_KIND_CONSOLE);
    checkU32("Q$Open starts the native reference count at 1",
             (Q9_u32)Q9M_ReadU16BE(poolBase + Q9M_PATHDESC_REF_OFF), 1);

    // Case 2: a second, independent path: next path number = 4.
    num2 = Q9M_ProcIOpen(1, name2Addr, &past, &openErr);
    checkU32("C2: second path number == 4", num2, 4);
    checkU32("C2: past pointer right for the LONGER name",
             past, name2Addr + (Q9_u32)sizeof(name2));
    checkU32("Q$Open classifies /dd/... as file system path",
             (Q9_u32)Q9M_ReadU16BE(poolBase + Q9M_PATHDESC_SIZE
                                   + Q9M_PATHDESC_KIND_OFF),
             Q9M_PATH_KIND_FILESYSTEM);

    // Cases 3+4: the pool has 2 free slots left: both succeed.
    num3 = Q9M_ProcIOpen(0, name1Addr, &past, &openErr);
    num4 = Q9M_ProcIOpen(0, name1Addr, &past, &openErr);
    checkU32("C3: third path number == 5", num3, 5);
    checkU32("C4: fourth path number == 6", num4, 6);

    // Case 5: pool exhausted (all 4 slots taken): must fail cleanly with 0, no crash.
    num5 = Q9M_ProcIOpen(0, name1Addr, &past, &openErr);
    checkU32("C5: pool exhausted: result 0", num5, 0);

    // Native open checks the path grammar and access flags before taking a descriptor.
    {
        static const char badPath[] = "/dd//broken";
        buildFreeList(poolBase, Q9M_PATHDESC_SIZE, 4, Q9M_PATHPOOL_FREE_ADDR);
        num5 = Q9M_ProcIOpen(0, (Q9_u32)(unsigned long)badPath, &past, &openErr);
        checkU32("C5a: malformed path is rejected", num5, 0);
        checkU32("C5a: malformed path reports $D7", openErr, 0x00D7);
        num5 = Q9M_ProcIOpen(0x20, name1Addr, &past, &openErr);
        checkU32("C5b: unsupported access bits are rejected", num5, 0);
        checkU32("C5b: unsupported access bits report $CB", openErr, 0x00CB);

        {
            static const char directoryPath[] = "/dd/SYS";
            buildFreeList(poolBase, Q9M_PATHDESC_SIZE, 4, Q9M_PATHPOOL_FREE_ADDR);
            num5 = Q9M_ProcIOpen(0x80, (Q9_u32)(unsigned long)directoryPath,
                                 &past, &openErr);
            checkU32("C5c: a directory path can be opened", num5, 3);
            checkU32("C5c: a directory path is classified as directory",
                     (Q9_u32)Q9M_ReadU16BE(poolBase + Q9M_PATHDESC_KIND_OFF),
                     Q9M_PATH_KIND_DIRECTORY);
        }
    }

    // The native open also publishes the process local path number (the table used by the I/O
    // manager and native I/O).
    printf("\n--- process local path table ---\n");
    Q9M_SetU32(Q9_D_PROC, (Q9_u32)(unsigned long)processDesc);
    memset(processDesc, 0, sizeof(processDesc));
    buildFreeList(poolBase, Q9M_PATHDESC_SIZE, 4, Q9M_PATHPOOL_FREE_ADDR);
    num1 = Q9M_ProcIOpen(0, name1Addr, &past, &openErr);
    checkU32("C6: process local open starts at path 3", num1, 3);
    checkU32("C6: path[3] holds the published path number",
             (Q9_u32)Q9M_ReadU16BE((Q9_u32)(unsigned long)processDesc
                                   + Q9M_PROCDESC_PATH_OFF + 3UL * 2UL), 3);
    checkU32("C6: native lookup resolves local path 3",
             Q9M_ProcPathDesc(3, &openErr), poolBase);
    checkU32("C6: native lookup reports console kind",
             (Q9_u32)Q9M_ReadU16BE(Q9M_ProcPathDesc(3, &openErr) +
                                   Q9M_PATHDESC_KIND_OFF),
             Q9M_PATH_KIND_CONSOLE);
    {
        Q9_u16 stateKind = 0, stateRefs = 0, stateErr = 0;
        Q9_u8 stateMode = 0;
        Q9_u32 statePosition = 99;
        checkU32("C6: native state lookup succeeds",
                 (Q9_u32)Q9M_ProcPathState(3, &stateKind, &stateMode,
                                           &stateRefs, &statePosition,
                                           &stateErr), 1);
        checkU32("C6: native state shows the kind", stateKind,
                 Q9M_PATH_KIND_CONSOLE);
        checkU32("C6: native state shows the mode", stateMode, 3);
        checkU32("C6: native state shows the references", stateRefs, 1);
        checkU32("C6: native state starts at position zero", statePosition, 0);
        checkU32("C6: native state has no error", stateErr, 0);
    }
    checkU32("C6: console backend supports write",
             (Q9_u32)Q9M_ProcPathSupports(3, Q9M_NATIVE_OP_WRITE, &openErr), 1);
    checkU32("C6: console backend supports close",
             (Q9_u32)Q9M_ProcPathSupports(3, Q9M_NATIVE_OP_CLOSE, &openErr), 1);
    num2 = Q9M_ProcIOpen(1, name2Addr, &past, &openErr);
    checkU32("C7: second process local open uses path 4", num2, 4);
    checkU32("C7: path[4] holds the published path number",
             (Q9_u32)Q9M_ReadU16BE((Q9_u32)(unsigned long)processDesc
                                   + Q9M_PROCDESC_PATH_OFF + 4UL * 2UL), 4);
    checkU32("C7: read access on a read-only path is allowed",
             (Q9_u32)Q9M_ProcPathCheckAccess(4, 1, &openErr), 1);
    checkU32("C7: write access on a read-only path is refused",
             (Q9_u32)Q9M_ProcPathCheckAccess(4, 2, &openErr), 0);
    checkU32("C7: refused write reports $CB", openErr, 0x00CB);
    checkU32("C7: file system backend is not taken for console",
             (Q9_u32)Q9M_ProcPathSupports(4, Q9M_NATIVE_OP_WRITE, &openErr), 0);
    checkU32("C7: missing file system backend reports $D0", openErr, 0x00D0);
    {
        static unsigned char motdBuffer[32];
        Q9_u32 motdCount = 0;
        memset(motdBuffer, 0, sizeof(motdBuffer));
        checkU32("C7: native read-only motd backend succeeds",
                 (Q9_u32)Q9M_ProcNativeRead(4,
                     (Q9_u32)(unsigned long)motdBuffer, 32,
                     &motdCount, &openErr), 1);
        checkU32("C7: native motd backend returns its complete content",
                 motdCount, 15);
        checkU32("C7: native motd backend advances the position",
                 Q9M_ReadU32BE_At(poolBase + Q9M_PATHDESC_SIZE
                                  + Q9M_PATHDESC_POS_OFF), 15);
        checkU32("C7: native motd backend has no error", openErr, 0);

        checkU32("C7: native close releases the local path",
                 (Q9_u32)Q9M_ProcNativeClose(4, &openErr), 1);
        checkU32("C7: native close clears path[4]",
                 (Q9_u32)Q9M_ReadU16BE((Q9_u32)(unsigned long)processDesc
                                       + Q9M_PROCDESC_PATH_OFF + 4UL * 2UL), 0);
        checkU32("C7: a closed native path can no longer be resolved",
                 Q9M_ProcPathDesc(4, &openErr), 0);
        checkU32("C7: a closed native path reports $C9", openErr, 0x00C9);

        num2 = Q9M_ProcIOpen(1, name2Addr, &past, &openErr);
        checkU32("C7: the native path can be reopened after close", num2, 4);
        checkU32("C7: a reopened native path starts at a fresh position",
                 Q9M_ReadU32BE_At(poolBase + Q9M_PATHDESC_SIZE
                                  + Q9M_PATHDESC_POS_OFF), 0);
    }

    // A second process gets its own local path 3, but the global descriptor number must still
    // name the third pool slot.
    Q9M_SetU32(Q9_D_PROC, (Q9_u32)(unsigned long)processDesc2);
    num3 = Q9M_ProcIOpen(0, name1Addr, &past, &openErr);
    checkU32("C8: the second process starts at local path 3 too", num3, 3);
    checkU32("C8: path[3] of the second process stores global descriptor 5",
             (Q9_u32)Q9M_ReadU16BE((Q9_u32)(unsigned long)processDesc2
                                   + Q9M_PROCDESC_PATH_OFF + 3UL * 2UL), 5);
    checkU32("C8: the global descriptor keeps pool number 5",
             (Q9_u32)Q9M_ReadU16BE(poolBase + 2UL * Q9M_PATHDESC_SIZE
                                    + Q9M_PATHDESC_NUM_OFF), 5);
    checkU32("C8: an invalid local path is refused",
             Q9M_ProcPathDesc(2, &openErr), 0);
    checkU32("C8: an invalid local path reports $C9", openErr, 0x00C9);

    // Q$AllPD (callcode $30): index 0 is skipped, the descriptor carries its own number
    // big-endian at offset 0, the pointer lands in the right table slot, used slots are
    // skipped, and both error cases give the right codes.
    {
        static unsigned char dbt[4 + 8 * 4];
        Q9_u32 dbtAddr = (Q9_u32)(unsigned long)dbt;
        Q9_u32 desc = 0;
        Q9_u16 num = 0, err = 0;
        int ok;

        printf("\n--- Q$AllPD ---\n");

        memset(dbt, 0, sizeof dbt);
        dbt[0] = 0; dbt[1] = 8;  // highest index = 8, big-endian
        buildFreeList(poolBase, 256, 4, Q9M_PATHPOOL_FREE_ADDR);

        ok = Q9M_ProcAllPD(dbtAddr, &desc, &num, &err);
        checkU32("Q$AllPD success", (Q9_u32)ok, 1);
        checkU32("Q$AllPD first number is 1 (index 0 skipped)", (Q9_u32)num, 1);
        checkU32("Q$AllPD descriptor = first pool slot", desc, poolBase);
        checkU32("Q$AllPD number big-endian in the descriptor", (Q9_u32)Q9M_ReadU16BE(desc), 1);
        // Only the low 32 bits are compared: the table slots are 4 bytes wide, a host pointer
        // does not fit completely.
        checkU32("Q$AllPD table slot 1 points to the descriptor", Q9M_ReadU32BE_At(dbtAddr + 4), desc & 0xFFFFFFFFUL);

        ok = Q9M_ProcAllPD(dbtAddr, &desc, &num, &err);
        checkU32("Q$AllPD second number is 2", (Q9_u32)num, 2);
        checkU32("Q$AllPD table slot 2 points to the descriptor", Q9M_ReadU32BE_At(dbtAddr + 8), desc & 0xFFFFFFFFUL);

        // A used slot is skipped
        memset(dbt, 0, sizeof dbt);
        dbt[0] = 0; dbt[1] = 8;
        Q9M_WriteU32BE_At(dbtAddr + 4, 0xDEADBEEFUL);  // slot 1 used
        buildFreeList(poolBase, 256, 4, Q9M_PATHPOOL_FREE_ADDR);
        ok = Q9M_ProcAllPD(dbtAddr, &desc, &num, &err);
        checkU32("Q$AllPD skips the used slot 1", (Q9_u32)num, 2);

        // Table full
        memset(dbt, 0, sizeof dbt);
        dbt[0] = 0; dbt[1] = 2;
        Q9M_WriteU32BE_At(dbtAddr + 4, 0x11111111UL);
        Q9M_WriteU32BE_At(dbtAddr + 8, 0x22222222UL);
        ok = Q9M_ProcAllPD(dbtAddr, &desc, &num, &err);
        checkU32("Q$AllPD full table fails", (Q9_u32)ok, 0);
        checkU32("Q$AllPD full table reports $C8", (Q9_u32)err, 0x00C8);

        // Table pointer 0
        ok = Q9M_ProcAllPD(0, &desc, &num, &err);
        checkU32("Q$AllPD table pointer 0 fails", (Q9_u32)ok, 0);
        checkU32("Q$AllPD table pointer 0 reports $D2", (Q9_u32)err, 0x00D2);

        // Pool exhausted
        memset(dbt, 0, sizeof dbt);
        dbt[0] = 0; dbt[1] = 8;
        Q9M_SetU32(Q9M_PATHPOOL_FREE_ADDR, 0);
        ok = Q9M_ProcAllPD(dbtAddr, &desc, &num, &err);
        checkU32("Q$AllPD exhausted pool fails", (Q9_u32)ok, 0);
        checkU32("Q$AllPD exhausted pool reports $C8", (Q9_u32)err, 0x00C8);
    }

    // Q$PrsNam (callcode $10): leading '/' are skipped, A1/A0/length/delimiter are right,
    // multi-part paths return the FIRST element, the error cases report $D7.
    {
        static const char p1[] = "/term";
        static const char p2[] = "/dd/SYS/motd";
        static const char p3[] = "term ";
        static const char p4[] = "///";
        static const char p5[] = "";
        Q9_u32 nameStart = 0, past = 0;
        Q9_u16 len = 0, delim = 0, err = 0;
        int ok;

        printf("\n--- Q$PrsNam ---\n");

        ok = Q9M_ProcPrsNam((Q9_u32)(unsigned long)p1, &nameStart, &past, &len, &delim, &err);
        checkU32("Q$PrsNam \"/term\" success", (Q9_u32)ok, 1);
        // A1 = behind the last name character (no delimiter skipping); A0 = start of the name
        // (behind a leading '/'). "/term" has no delimiter (delimiter is NUL).
        checkU32("Q$PrsNam \"/term\" A1 behind the last character ('m'+1)", nameStart, (Q9_u32)(unsigned long)(p1 + 5));
        checkU32("Q$PrsNam \"/term\" length 4", (Q9_u32)len, 4);
        checkU32("Q$PrsNam \"/term\" delimiter 0", (Q9_u32)delim, 0);
        checkU32("Q$PrsNam \"/term\" A0 at the name start (\"term\")", past, (Q9_u32)(unsigned long)(p1 + 1));

        ok = Q9M_ProcPrsNam((Q9_u32)(unsigned long)p2, &nameStart, &past, &len, &delim, &err);
        checkU32("Q$PrsNam \"/dd/SYS/motd\" returns the first element", (Q9_u32)len, 2);
        checkU32("Q$PrsNam \"/dd/...\" delimiter '/'", (Q9_u32)delim, '/');
        // A0 must be the START of the current name (p2+1, "dd"): the file manager keeps exactly
        // this pointer for its later Q$CmpNam compare. Returning "behind the delimiter" made the
        // compare run against a too far advanced address on every second directory level.
        checkU32("Q$PrsNam \"/dd/...\" A0 at the name start (\"dd\")",
                 past, (Q9_u32)(unsigned long)(p2 + 1));
        checkU32("Q$PrsNam \"/dd/...\" A1 on the delimiter after \"dd\"",
                 nameStart, (Q9_u32)(unsigned long)(p2 + 3));

        // Chained call: the file manager adds the delimiter skip to A1 itself; A0 is only the
        // compare pointer of the CURRENT element. The next input pointer is (A1)+1, not A0.
        {
            Q9_u32 nameStart2 = 0, past2 = 0;
            Q9_u16 len2 = 0, delim2 = 0, err2 = 0;
            int ok2 = Q9M_ProcPrsNam(nameStart + 1U, &nameStart2, &past2, &len2, &delim2, &err2);
            checkU32("Q$PrsNam chained call returns \"SYS\" (length 3)", (Q9_u32)ok2, 1);
            checkU32("Q$PrsNam chained call length 3", (Q9_u32)len2, 3);
            checkU32("Q$PrsNam chained call A0 at the name start (\"SYS\")", past2, nameStart + 1U);
            checkU32("Q$PrsNam chained call A1 on the delimiter after \"SYS\"", nameStart2, nameStart + 4U);
        }

        ok = Q9M_ProcPrsNam((Q9_u32)(unsigned long)p3, &nameStart, &past, &len, &delim, &err);
        checkU32("Q$PrsNam without leading '/' succeeds", (Q9_u32)ok, 1);
        checkU32("Q$PrsNam \"term \" delimiter blank", (Q9_u32)delim, ' ');

        ok = Q9M_ProcPrsNam((Q9_u32)(unsigned long)p4, &nameStart, &past, &len, &delim, &err);
        checkU32("Q$PrsNam delimiters only fails", (Q9_u32)ok, 0);
        checkU32("Q$PrsNam delimiters only reports $D7", (Q9_u32)err, 0x00D7);

        ok = Q9M_ProcPrsNam((Q9_u32)(unsigned long)p5, &nameStart, &past, &len, &delim, &err);
        checkU32("Q$PrsNam empty path fails", (Q9_u32)ok, 0);

        ok = Q9M_ProcPrsNam(0, &nameStart, &past, &len, &delim, &err);
        checkU32("Q$PrsNam null pointer fails", (Q9_u32)ok, 0);
        checkU32("Q$PrsNam null pointer reports $D7", (Q9_u32)err, 0x00D7);
    }

    // Q$RetPD (callcode $31), counterpart of Q$AllPD (D0.w = number, A0 = table): releasing
    // clears the table slot, the descriptor goes back to the pool, and all three error cases.
    {
        static unsigned char dbt[4 + 8 * 4];
        Q9_u32 dbtAddr = (Q9_u32)(unsigned long)dbt;
        Q9_u32 desc = 0;
        Q9_u16 num = 0, err = 0;
        int ok;

        printf("\n--- Q$RetPD ---\n");

        memset(dbt, 0, sizeof dbt);
        dbt[0] = 0; dbt[1] = 8;
        buildFreeList(poolBase, 256, 4, Q9M_PATHPOOL_FREE_ADDR);
        g_freedDesc = 0; g_freedCount = 0;

        ok = Q9M_ProcAllPD(dbtAddr, &desc, &num, &err);
        checkU32("Q$RetPD setup: AllPD returns number 1", (Q9_u32)num, 1);

        ok = Q9M_ProcRetPD(dbtAddr, num, &err);
        checkU32("Q$RetPD success", (Q9_u32)ok, 1);
        checkU32("Q$RetPD table slot is free again", Q9M_ReadU32BE_At(dbtAddr + 4), 0);
        checkU32("Q$RetPD returns exactly one descriptor", (Q9_u32)g_freedCount, 1);
        checkU32("Q$RetPD returns the descriptor of the table slot",
                 (Q9_u32)(g_freedDesc & 0xFFFFFFFFUL), desc & 0xFFFFFFFFUL);

        ok = Q9M_ProcRetPD(dbtAddr, 0, &err);
        checkU32("Q$RetPD number 0 fails", (Q9_u32)ok, 0);
        checkU32("Q$RetPD number 0 reports $C9", (Q9_u32)err, 0x00C9);

        ok = Q9M_ProcRetPD(dbtAddr, 9, &err);
        checkU32("Q$RetPD number above the highest index fails", (Q9_u32)ok, 0);
        checkU32("Q$RetPD number above the highest index reports $C9", (Q9_u32)err, 0x00C9);

        ok = Q9M_ProcRetPD(dbtAddr, 5, &err);
        checkU32("Q$RetPD already free slot fails", (Q9_u32)ok, 0);
        checkU32("Q$RetPD already free slot reports $C9", (Q9_u32)err, 0x00C9);

        ok = Q9M_ProcRetPD(0, 1, &err);
        checkU32("Q$RetPD null table fails", (Q9_u32)ok, 0);
        checkU32("Q$RetPD null table reports $D2", (Q9_u32)err, 0x00D2);

        checkU32("Q$RetPD releases nothing in any error case", (Q9_u32)g_freedCount, 1);
    }

    // Q$CmpNam (callcode $11). The pattern is NOT NUL terminated on purpose; the length comes
    // separately, as for a call from the middle of a path name.
    {
        Q9_u16 err;
        int    ok;
        static const char pool[] = "startup/CMDS/echo";  // the pattern is limited by length

        struct { const char *pat; unsigned len; const char *tgt; int want; const char *label; } cases[] = {
            { "startup", 7, "startup",  1, "equal names match" },
            { "STARTUP", 7, "startup",  1, "upper case in the pattern counts as equal" },
            { "startup", 7, "STARTUP",  1, "upper case in the target counts as equal" },
            { "startup", 7, "startupx", 0, "a longer target does not match" },
            { "startupx", 8, "startup", 0, "a longer pattern does not match" },
            { "start?p",  7, "startup", 1, "'?' matches exactly one character" },
            { "start?",   6, "startup", 0, "'?' does not match several characters" },
            { "*",        1, "startup", 1, "'*' alone matches any name" },
            { "*",        1, "",        1, "'*' matches the empty name too" },
            { "start*",   6, "startup", 1, "'*' at the end matches the rest" },
            { "*up",      3, "startup", 1, "'*' at the start matches the start" },
            { "st*up",    5, "startup", 1, "'*' in the middle matches in between" },
            { "st*up",    5, "startip", 0, "'*' does not save a wrong rest" },
            { "*t*p",     4, "startup", 1, "two '*' in the same pattern" },
            { "s*",       2, "",        0, "a pattern with required characters misses the empty name" },
            { "",         0, "",        1, "the empty pattern matches the empty name" },
            { "",         0, "startup", 0, "the empty pattern matches no name" },
            { "**",       2, "startup", 1, "two '*' in a row" },
        };
        unsigned i;

        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            err = 0xFFFF;
            ok = Q9M_ProcCmpNam((Q9_u32)(unsigned long)cases[i].pat,
                                (Q9_u16)cases[i].len,
                                (Q9_u32)(unsigned long)cases[i].tgt, &err);
            checkU32(cases[i].label, (Q9_u32)ok, (Q9_u32)cases[i].want);
            checkU32(cases[i].want ? "  ... without error code" : "  ... with $A5 (differ)",
                     (Q9_u32)err, cases[i].want ? 0U : 0x00A5U);
        }

        // The length really limits the pattern: the same buffer, only the first 7 characters count.
        err = 0xFFFF;
        ok = Q9M_ProcCmpNam((Q9_u32)(unsigned long)pool, 7,
                            (Q9_u32)(unsigned long)"startup", &err);
        checkU32("the pattern length cuts the buffer", (Q9_u32)ok, 1);

        ok = Q9M_ProcCmpNam(0, 3, (Q9_u32)(unsigned long)"abc", &err);
        checkU32("null pattern pointer fails", (Q9_u32)ok, 0);
        checkU32("null pattern pointer reports $A5", (Q9_u32)err, 0x00A5U);

        ok = Q9M_ProcCmpNam((Q9_u32)(unsigned long)"abc", 3, 0, &err);
        checkU32("null target pointer fails", (Q9_u32)ok, 0);
    }

    // Q$FindPD (callcode $2F): number -> descriptor address, the pure lookup half of
    // Q$AllPD/Q$RetPD.
    {
        static unsigned char dbt2[4 + 8 * 4];
        Q9_u32 dbtAddr = (Q9_u32)(unsigned long)dbt2;
        Q9_u32 desc = 0;
        Q9_u16 err;
        int ok;

        memset(dbt2, 0, sizeof(dbt2));
        dbt2[0] = 0; dbt2[1] = 8;  // highest index = 8
        // Slot 3 to a made-up but recognizable value. Entry idx is at idx*4; the head takes the
        // first four bytes, so index 0 is invalid.
        dbt2[3 * 4 + 0] = 0x00; dbt2[3 * 4 + 1] = 0x12;
        dbt2[3 * 4 + 2] = 0x34; dbt2[3 * 4 + 3] = 0x56;

        err = 0xFFFF;
        ok = Q9M_ProcFindPD(dbtAddr, 3, &desc, &err);
        checkU32("Q$FindPD finds a taken slot", (Q9_u32)ok, 1);
        checkU32("Q$FindPD returns its descriptor address", desc, 0x00123456UL);
        checkU32("Q$FindPD reports no error", (Q9_u32)err, 0);

        err = 0;
        ok = Q9M_ProcFindPD(dbtAddr, 4, &desc, &err);
        checkU32("Q$FindPD reports a free slot as failure", (Q9_u32)ok, 0);
        checkU32("Q$FindPD uses $C9 for it", (Q9_u32)err, 0x00C9UL);

        err = 0;
        ok = Q9M_ProcFindPD(dbtAddr, 0, &desc, &err);
        checkU32("Q$FindPD refuses number 0 (offset 0 is the head)", (Q9_u32)ok, 0);
        err = 0;
        ok = Q9M_ProcFindPD(dbtAddr, 9, &desc, &err);
        checkU32("Q$FindPD refuses a number above the highest index", (Q9_u32)ok, 0);
        err = 0;
        ok = Q9M_ProcFindPD(0, 3, &desc, &err);
        checkU32("Q$FindPD refuses the null table", (Q9_u32)ok, 0);
        checkU32("Q$FindPD uses $D2 for it", (Q9_u32)err, 0x00D2UL);

        // Q$AllPD and Q$FindPD must fit: what the one hands out, the other must find again.
        {
            Q9_u32 alloc = 0;
            Q9_u16 num = 0;

            memset(dbt2, 0, sizeof(dbt2));
            dbt2[0] = 0; dbt2[1] = 8;
            if (Q9M_ProcAllPD(dbtAddr, &alloc, &num, &err)) {
                desc = 0;
                ok = Q9M_ProcFindPD(dbtAddr, num, &desc, &err);
                checkU32("Q$FindPD finds again what Q$AllPD handed out", (Q9_u32)ok, 1);
                checkU32("and returns the same descriptor", desc, alloc & 0xFFFFFFFFUL);
            }
        }
    }

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
