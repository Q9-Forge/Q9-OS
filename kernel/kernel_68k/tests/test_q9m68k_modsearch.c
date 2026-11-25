//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_modsearch.c
//
// Description:  Host test of the module name compare of q9m68k_modsearch.c. Region addresses are
//               4-byte values on the target; a 64-bit host cannot map memory below 4 GB, so the
//               full scan loop is tested on the target only. Q9M_NamesMatch is tested here directly
//               (case folding, zero end, length limit). Exit code 0 = all tests passed.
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

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

// Copy of Q9M_NamesMatch from q9m68k_modsearch.c (the rest of that file needs target addresses
// and other modules); keep both in step.
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_NamesMatch
// Description:  Case-insensitive compare of a module name with a target name.
// Parameter:    const Q9_u8 *moduleName
//               Q9_u32 nameMaxLen
//               const char *targetName
// Return:       int
//-------------------------------------------------------------------------------------------------
static int Q9M_NamesMatch(const Q9_u8 *moduleName, Q9_u32 nameMaxLen, const char *targetName)
{
    Q9_u32 i;

    for (i = 0; i < nameMaxLen; i++) {
        Q9_u8 a = moduleName[i];
        Q9_u8 b = (Q9_u8)targetName[i];
        Q9_u8 aLower = (a >= 'A' && a <= 'Z') ? (Q9_u8)(a + ('a' - 'A')) : a;
        Q9_u8 bLower = (b >= 'A' && b <= 'Z') ? (Q9_u8)(b + ('a' - 'A')) : b;

        if (aLower != bLower)
            return 0;
        if (a == 0)
            return 1;
    }
    return 0;
}

#include <stdio.h>
#include <string.h>

static int failures = 0;

//-------------------------------------------------------------------------------------------------
// Function:     check
// Description:  Compares a result with the expected value and counts failures.
// Parameter:    const char *label
//               int got
//               int want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void check(const char *label, int got, int want)
{
    if (got == want) {
        printf("[OK]   %-55s -> %d\n", label, got);
    } else {
        printf("[FAIL] %-55s -> %d (expected %d)\n", label, got, want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all checks.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    check("\"kernel\" == \"kernel\"", Q9M_NamesMatch((const Q9_u8 *)"kernel\0xx", 9, "kernel"), 1);
    check("\"KERNEL\" == \"kernel\" (upper case)", Q9M_NamesMatch((const Q9_u8 *)"KERNEL\0xx", 9, "kernel"), 1);
    check("\"KeRnEl\" == \"kernel\" (mixed)", Q9M_NamesMatch((const Q9_u8 *)"KeRnEl\0xx", 9, "kernel"), 1);
    check("\"init\" == \"kernel\" (wrong name)", Q9M_NamesMatch((const Q9_u8 *)"init\0xxxx", 9, "kernel"), 0);
    check("\"kernelx\" == \"kernel\" (prefix, no exact match)", Q9M_NamesMatch((const Q9_u8 *)"kernelx\0x", 9, "kernel"), 0);
    check("\"kern\" == \"kernel\" (too short)", Q9M_NamesMatch((const Q9_u8 *)"kern\0xxxx", 9, "kernel"), 0);
    check("empty name, empty target", Q9M_NamesMatch((const Q9_u8 *)"\0xxxxxxxx", 9, ""), 1);
    check("nameMaxLen=0 (nothing readable)", Q9M_NamesMatch((const Q9_u8 *)"kernel\0xx", 0, "kernel"), 0);

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
