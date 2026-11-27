//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_setsys.c
//
// Description:  Host test of q9m68k_setsys.c (Q$SetSys). Exit code 0 = all tests passed.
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
// 26-11-27| 0.11| D_ProcSz $2000                                                           | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>

static unsigned char g_fakeGlobals[0x2000];

#define Q9M_SETSYS_ADDR(offset) ((unsigned long)(g_fakeGlobals + (offset)))

#define Q9M_SetSysScratch_VarCode ((unsigned long)(g_fakeGlobals + 0x00))
#define Q9M_SetSysScratch_Flags   ((unsigned long)(g_fakeGlobals + 0x10))
#define Q9M_SetSysScratch_Value   ((unsigned long)(g_fakeGlobals + 0x20))
#define Q9M_SetSysScratch_Error   ((unsigned long)(g_fakeGlobals + 0x30))
#define Q9M_SetSysScratch_Success ((unsigned long)(g_fakeGlobals + 0x40))

// D_MinPty/D_MaxAge live in the scheduler; simple replacement cells here.
static unsigned long g_minPty = 0, g_maxAge = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedGetMinPty
// Description:  Replacement of the scheduler access.
// Parameter:    none
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_SchedGetMinPty(void) { return g_minPty; }
void Q9M_SchedSetMinPty(unsigned long v) { g_minPty = v & 0xFFFFUL; }
unsigned long Q9M_SchedGetMaxAge(void) { return g_maxAge; }
void Q9M_SchedSetMaxAge(unsigned long v) { g_maxAge = v & 0xFFFFUL; }

#include "q9m68k_setsys.c"

static int g_failures = 0;

//-------------------------------------------------------------------------------------------------
// Function:     checkU32
// Description:  Compares a value with the expected one and counts failures.
// Parameter:    const char *label
//               unsigned long got
//               unsigned long want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkU32(const char *label, unsigned long got, unsigned long want)
{
    if (got != want) {
        printf("FAIL %s: got=0x%lx want=0x%lx\n", label, got, want);
        g_failures++;
    } else {
        printf("ok   %s\n", label);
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
    unsigned long value, error;
    int ok;

    // Case 1: reading the known malloc growth size (variable $7C) gives the default value.
    value = 0; error = 0xDEADUL;
    ok = Q9M_ProcSetSys(0x7CUL, Q9M_SETSYS_GETFLAG, 0UL, &value, &error);
    checkU32("C1: success", (unsigned long)ok, 1UL);
    checkU32("C1: value == 4096 (default growth size)", value, 4096UL);
    checkU32("C1: no error code", error, 0UL);

    // Case 2: reading an UNKNOWN variable fails with $D0 instead of faking 0 and success.
    value = 0xDEADBEEFUL; error = 0;
    ok = Q9M_ProcSetSys(0x99UL, Q9M_SETSYS_GETFLAG, 0UL, &value, &error);
    checkU32("C2: unknown variable -> failure", (unsigned long)ok, 0UL);
    checkU32("C2: value set to 0", value, 0UL);
    checkU32("C2: error $D0", error, 0xD0UL);

    // Case 3: writing the known variable persists and is returned by the next read.
    value = 0; error = 0xDEADUL;
    ok = Q9M_ProcSetSys(0x7CUL, 0UL /* no GETFLAG = write */, 12345UL, &value, &error);
    checkU32("C3: write reports success", (unsigned long)ok, 1UL);
    checkU32("C3: write returns the PREVIOUS value", value, 4096UL);
    checkU32("C3: no error code", error, 0UL);
    value = 0;
    ok = Q9M_ProcSetSys(0x7CUL, Q9M_SETSYS_GETFLAG, 0UL, &value, &error);
    checkU32("C3: the following read returns the stored value", value, 12345UL);

    value = 0; error = 0xDEADUL;
    ok = Q9M_ProcSetSys(0x28UL, Q9M_SETSYS_GETFLAG, 0UL, &value, &error);
    checkU32("C3a: D_TckSec reports success", (unsigned long)ok, 1UL);
    checkU32("C3a: D_TckSec starts with 100", value, 100UL);
    ok = Q9M_ProcSetSys(0x28UL, 0UL, 200UL, &value, &error);
    checkU32("C3a: D_TckSec can be set", (unsigned long)ok, 1UL);
    ok = Q9M_ProcSetSys(0x28UL, Q9M_SETSYS_GETFLAG, 0UL, &value, &error);
    checkU32("C3a: D_TckSec persists", value, 200UL);

    value = 0; error = 0xDEADUL;
    ok = Q9M_ProcSetSys(0x76UL, Q9M_SETSYS_GETFLAG, 0UL, &value, &error);
    checkU32("C3b: D_TSlice reports success", (unsigned long)ok, 1UL);
    checkU32("C3b: D_TSlice starts with 2", value, 2UL);

    // Case 3c: checked system globals are readable.
    *(unsigned long *)(g_fakeGlobals + 0x6CUL) = 0x00800000UL;
    value = 0; error = 0xDEADUL;
    ok = Q9M_ProcSetSys(0x6CUL, Q9M_SETSYS_GETFLAG, 0UL, &value, &error);
    checkU32("C3c: D_TotRAM is readable", (unsigned long)ok, 1UL);
    checkU32("C3c: D_TotRAM returns the global value", value, 0x00800000UL);

    *(unsigned long *)(g_fakeGlobals + 0x4CUL) = 0x00123456UL;
    value = 0;
    ok = Q9M_ProcSetSys(0x4CUL, Q9M_SETSYS_GETFLAG, 0UL, &value, &error);
    checkU32("C3d: D_Proc is readable", (unsigned long)ok, 1UL);
    checkU32("C3d: D_Proc returns the pointer value", value, 0x00123456UL);

    *(unsigned long *)(g_fakeGlobals + 0x1BE0UL) = 9876UL;
    value = 0;
    ok = Q9M_ProcSetSys(0x54UL, Q9M_SETSYS_GETFLAG, 0UL, &value, &error);
    checkU32("C3e: D_Ticks is readable", (unsigned long)ok, 1UL);
    checkU32("C3e: D_Ticks returns the kernel counter", value, 9876UL);

    *(unsigned long *)(g_fakeGlobals + 0x59CUL) = 0x00AABBCCUL;
    value = 0;
    ok = Q9M_ProcSetSys(0x59CUL, Q9M_SETSYS_GETFLAG, 0UL, &value, &error);
    checkU32("C3g: D_SysDbg is readable", (unsigned long)ok, 1UL);
    checkU32("C3g: D_SysDbg returns the pointer value", value, 0x00AABBCCUL);

    *(unsigned long *)(g_fakeGlobals + 0x4CUL) = 0UL;  // no running process (kernel context): may write
    // Writing known globals that cannot change: $E1 (bad parameter).
    value = 0xDEADUL; error = 0;
    ok = Q9M_ProcSetSys(0x6CUL, 0UL, 1UL, &value, &error);
    checkU32("C3f: D_TotRAM stays read only", (unsigned long)ok, 0UL);
    checkU32("C3f: D_TotRAM write error $E1", error, 0xE1UL);

    // Case 4: the bridge Q9M_SysSetSysImpl uses the right cells (success).
    *(unsigned long *)Q9M_SetSysScratch_VarCode = 0x7CUL;
    *(unsigned long *)Q9M_SetSysScratch_Flags   = Q9M_SETSYS_GETFLAG;
    *(unsigned long *)Q9M_SetSysScratch_Value   = 0xFFFFFFFFUL;
    *(unsigned long *)Q9M_SetSysScratch_Success = 0xFFFFFFFFUL;
    Q9M_SysSetSysImpl();
    checkU32("C4: bridge returns the stored value",
             *(unsigned long *)Q9M_SetSysScratch_Value, 12345UL);
    checkU32("C4: bridge sets Success=1",
             *(unsigned long *)Q9M_SetSysScratch_Success, 1UL);

    // Case 5: bridge on failure.
    *(unsigned long *)Q9M_SetSysScratch_VarCode = 0x99UL;
    *(unsigned long *)Q9M_SetSysScratch_Flags   = Q9M_SETSYS_GETFLAG;
    *(unsigned long *)Q9M_SetSysScratch_Success = 0xFFFFFFFFUL;
    *(unsigned long *)Q9M_SetSysScratch_Error   = 0xFFFFFFFFUL;
    Q9M_SysSetSysImpl();
    checkU32("C5: bridge sets Success=0 for an unknown variable",
             *(unsigned long *)Q9M_SetSysScratch_Success, 0UL);
    checkU32("C5: bridge sets Error=0xD0",
             *(unsigned long *)Q9M_SetSysScratch_Error, 0xD0UL);

    // Sizes, rights, D_MinPty/D_MaxAge, D_ProcSz.
    {
        static unsigned char fakePd[0x40];
        unsigned long *userCell = (unsigned long *)(fakePd + 0x14UL);

        *(unsigned long *)(g_fakeGlobals + 0x4CUL) = (unsigned long)fakePd;
        *userCell = 0x00000007UL;  // group 0, user 7: super user

        value = 0xDEADUL; error = 0;
        ok = Q9M_ProcSetSys(0x55EUL, Q9M_SETSYS_GETFLAG | 2UL, 0UL, &value, &error);
        checkU32("S-a: read D_MinPty (word)", (unsigned long)ok, 1UL);
        checkU32("S-a: D_MinPty starts with 0", value, 0UL);
        ok = Q9M_ProcSetSys(0x55EUL, 2UL, 5UL, &value, &error);
        checkU32("S-a: super user may set D_MinPty", (unsigned long)ok, 1UL);
        checkU32("S-a: write returns the previous value (0)", value, 0UL);
        checkU32("S-a: the scheduler value is set", g_minPty, 5UL);
        ok = Q9M_ProcSetSys(0x55EUL, Q9M_SETSYS_GETFLAG | 2UL, 0UL, &value, &error);
        checkU32("S-a: read afterwards gives 5", value, 5UL);
        ok = Q9M_ProcSetSys(0x55EUL, 2UL, 0UL, &value, &error);
        checkU32("S-a: D_MinPty back to 0, previous value 5", value, 5UL);

        ok = Q9M_ProcSetSys(0x560UL, 2UL, 7UL, &value, &error);
        checkU32("S-b: set D_MaxAge", (unsigned long)ok, 1UL);
        checkU32("S-b: scheduler value", g_maxAge, 7UL);
        ok = Q9M_ProcSetSys(0x560UL, 2UL, 0UL, &value, &error);

        // Sizes
        ok = Q9M_ProcSetSys(0x55EUL, 2UL, 0x12345UL, &value, &error);
        checkU32("S-c: word write cuts to 16 bits", g_minPty, 0x2345UL);
        ok = Q9M_ProcSetSys(0x55EUL, 2UL, 0UL, &value, &error);
        g_minPty = 0x1234UL;
        ok = Q9M_ProcSetSys(0x55EUL, Q9M_SETSYS_GETFLAG | 1UL, 0UL, &value, &error);
        checkU32("S-c: byte read returns only the low byte", value, 0x34UL);
        ok = Q9M_ProcSetSys(0x55EUL, Q9M_SETSYS_GETFLAG | 3UL, 0UL, &value, &error);
        checkU32("S-c: size 3 -> failure", (unsigned long)ok, 0UL);
        checkU32("S-c: size 3 -> $E1", error, 0xE1UL);
        ok = Q9M_ProcSetSys(0x55EUL, Q9M_SETSYS_GETFLAG | 8UL, 0UL, &value, &error);
        checkU32("S-c: size 8 -> $E1", error, 0xE1UL);
        g_minPty = 0;

        // D_ProcSz
        ok = Q9M_ProcSetSys(0x3E2UL, Q9M_SETSYS_GETFLAG | 2UL, 0UL, &value, &error);
        checkU32("S-d: D_ProcSz readable", (unsigned long)ok, 1UL);
        checkU32("C5-d: D_ProcSz = 0x2000", value, 0x2000UL);
        ok = Q9M_ProcSetSys(0x3E2UL, 2UL, 1UL, &value, &error);
        checkU32("S-d: D_ProcSz cannot change ($E1)", error, 0xE1UL);
        // D_TSlice at the header offset is the same cell as $76
        ok = Q9M_ProcSetSys(0x42EUL, Q9M_SETSYS_GETFLAG | 2UL, 0UL, &value, &error);
        checkU32("S-d: D_TSlice ($42E) reads the same value as $76", value, 2UL);

        // Rights: a group other than 0 may read but not write
        *userCell = 0x00030007UL;  // group 3
        ok = Q9M_ProcSetSys(0x55EUL, 2UL, 9UL, &value, &error);
        checkU32("S-e: no super user: no write", (unsigned long)ok, 0UL);
        checkU32("S-e: error $A4 (no permission)", error, 0xA4UL);
        checkU32("S-e: value unchanged", g_minPty, 0UL);
        ok = Q9M_ProcSetSys(0x55EUL, Q9M_SETSYS_GETFLAG | 2UL, 0UL, &value, &error);
        checkU32("S-e: no super user may read", (unsigned long)ok, 1UL);
        ok = Q9M_ProcSetSys(0x99UL, 2UL, 1UL, &value, &error);
        checkU32("S-e: writing an unknown variable without rights fails", (unsigned long)ok, 0UL);
        *(unsigned long *)(g_fakeGlobals + 0x4CUL) = 0UL;
    }

    if (g_failures == 0) {
        printf("All tests passed.\n");
        return 0;
    }
    printf("%d test(s) failed.\n", g_failures);
    return 1;
}
