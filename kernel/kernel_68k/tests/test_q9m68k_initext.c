//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_initext.c
//
// Description:  Host test of Q9M_GetCpuCount (q9m68k_initext.c), included directly so test and
//               implementation cannot drift apart. Exit code 0 = all tests passed.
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

#include "q9m68k_initext.c"
#include <string.h>
#include <stdio.h>

static int failures = 0;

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
        printf("[OK]   %-45s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-45s = %lu (expected %lu)\n", label, (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     putU32BE
// Description:  Stores a big-endian long.
// Parameter:    Q9_u8 *p
//               Q9_u32 v
// Return:       void
//-------------------------------------------------------------------------------------------------
static void putU32BE(Q9_u8 *p, Q9_u32 v)
{
    p[0] = (Q9_u8)((v >> 24) & 0xFF);
    p[1] = (Q9_u8)((v >> 16) & 0xFF);
    p[2] = (Q9_u8)((v >> 8) & 0xFF);
    p[3] = (Q9_u8)(v & 0xFF);
}

//-------------------------------------------------------------------------------------------------
// Function:     putU16BE
// Description:  Stores a big-endian word.
// Parameter:    Q9_u8 *p
//               Q9_u16 v
// Return:       void
//-------------------------------------------------------------------------------------------------
static void putU16BE(Q9_u8 *p, Q9_u16 v)
{
    p[0] = (Q9_u8)((v >> 8) & 0xFF);
    p[1] = (Q9_u8)(v & 0xFF);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9_u8 mod[256];

    // Case 1: classic init module without extension (HdExt = 0) -> default
    memset(mod, 0, sizeof(mod));
    check("classic, HdExt=0", Q9M_GetCpuCount(mod, sizeof(mod)), Q9M_DEFAULT_CPU_COUNT);

    // Case 2: valid extension, cpuCount=4
    memset(mod, 0, sizeof(mod));
    putU32BE(mod + Q9M_HDREXT_OFF, 0x80);
    putU16BE(mod + Q9M_HDREXTSZ_OFF, Q9M_INITEXT_SIZE);
    putU32BE(mod + 0x80, Q9M_INITEXT_MAGIC);
    putU16BE(mod + 0x80 + 4, Q9M_INITEXT_VERSION);
    putU32BE(mod + 0x80 + 8, 4);
    check("valid, cpuCount=4", Q9M_GetCpuCount(mod, sizeof(mod)), 4);

    // Case 3: wrong magic -> default (a foreign block must not be misread)
    memset(mod, 0, sizeof(mod));
    putU32BE(mod + Q9M_HDREXT_OFF, 0x80);
    putU16BE(mod + Q9M_HDREXTSZ_OFF, Q9M_INITEXT_SIZE);
    putU32BE(mod + 0x80, 0xDEADBEEFUL);
    putU16BE(mod + 0x80 + 4, Q9M_INITEXT_VERSION);
    putU32BE(mod + 0x80 + 8, 4);
    check("wrong magic", Q9M_GetCpuCount(mod, sizeof(mod)), Q9M_DEFAULT_CPU_COUNT);

    // Case 4: wrong size (the size is the version discriminator) -> default
    memset(mod, 0, sizeof(mod));
    putU32BE(mod + Q9M_HDREXT_OFF, 0x80);
    putU16BE(mod + Q9M_HDREXTSZ_OFF, 32);
    putU32BE(mod + 0x80, Q9M_INITEXT_MAGIC);
    putU16BE(mod + 0x80 + 4, Q9M_INITEXT_VERSION);
    putU32BE(mod + 0x80 + 8, 4);
    check("wrong HdExtSz (32 instead of 64)", Q9M_GetCpuCount(mod, sizeof(mod)), Q9M_DEFAULT_CPU_COUNT);

    // Case 5: cpuCount=0 in an otherwise valid extension -> default
    memset(mod, 0, sizeof(mod));
    putU32BE(mod + Q9M_HDREXT_OFF, 0x80);
    putU16BE(mod + Q9M_HDREXTSZ_OFF, Q9M_INITEXT_SIZE);
    putU32BE(mod + 0x80, Q9M_INITEXT_MAGIC);
    putU16BE(mod + 0x80 + 4, Q9M_INITEXT_VERSION);
    putU32BE(mod + 0x80 + 8, 0);
    check("cpuCount=0 in a valid extension", Q9M_GetCpuCount(mod, sizeof(mod)), Q9M_DEFAULT_CPU_COUNT);

    // Case 6: extension outside the safely readable range
    memset(mod, 0, sizeof(mod));
    putU32BE(mod + Q9M_HDREXT_OFF, 0x80);
    putU16BE(mod + Q9M_HDREXTSZ_OFF, Q9M_INITEXT_SIZE);
    putU32BE(mod + 0x80, Q9M_INITEXT_MAGIC);
    putU16BE(mod + 0x80 + 4, Q9M_INITEXT_VERSION);
    putU32BE(mod + 0x80 + 8, 8);
    check("outside availableLen (only 0x80 bytes)", Q9M_GetCpuCount(mod, 0x80), Q9M_DEFAULT_CPU_COUNT);

    // Case 7: null pointer
    check("null pointer", Q9M_GetCpuCount(0, 100), Q9M_DEFAULT_CPU_COUNT);

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
