//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_date.c
//
// Description:  Host test of q9m68k_date.c. The scratch cells are redirected to a test buffer
//               before the include. The expected values come from outside, not from the
//               implementation: 1970-01-01 is Julian day 2440587 (JULBASE); days of week follow
//               MOD(Julian + 2, 7) and were checked against the real calendar; 1582-10-15 is the
//               calendar change day.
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

static unsigned char g_globals[0x100];

#define Q9M_DATE_SCRATCH_TIME    ((unsigned long)(g_globals + 0x00))
#define Q9M_DATE_SCRATCH_DATE    ((unsigned long)(g_globals + 0x20))
#define Q9M_DATE_SCRATCH_ERROR   ((unsigned long)(g_globals + 0x40))
#define Q9M_DATE_SCRATCH_SUCCESS ((unsigned long)(g_globals + 0x60))

#include "q9m68k_date.c"

static int failures;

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
    if (got == want)
        printf("[OK]   %-62s = %lu\n", label, (unsigned long)got);
    else {
        printf("[FAIL] %-62s = %lu (expected %lu)\n", label,
               (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

#define PACK_DATE(y, m, d) (((Q9_u32)(y) << 16) | ((Q9_u32)(m) << 8) | (Q9_u32)(d))
#define PACK_TIME(h, mi, s) (((Q9_u32)(h) << 16) | ((Q9_u32)(mi) << 8) | (Q9_u32)(s))

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9_u32 seconds, julian, packedTime, packedDate;
    Q9_u16 err;

    memset(g_globals, 0, sizeof(g_globals));

    // The anchor: if this value is right, the zero point of the count is right.
    err = 0xFFFF;
    check("Q$Julian accepts 1970-01-01",
          (Q9_u32)Q9M_ProcJulian(PACK_TIME(0, 0, 0), PACK_DATE(1970, 1, 1),
                                 &seconds, &julian, &err), 1);
    check("Q$Julian gives JULBASE", julian, 2440587UL);
    check("Q$Julian reports no error", (Q9_u32)err, 0);

    // Day of week: MOD(Julian + 2, 7), 0 = Sunday; 1970-01-01 was a Thursday (4).
    check("day of week formula gives Thursday for 1970-01-01",
          (julian + 2UL) % 7UL, 4UL);

    Q9M_ProcJulian(PACK_TIME(0, 0, 0), PACK_DATE(2000, 1, 1), &seconds, &julian, &err);
    check("day of week formula gives Saturday for 2000-01-01",
          (julian + 2UL) % 7UL, 6UL);

    // Calendar change: 1582-10-15 was a Friday.
    Q9M_ProcJulian(PACK_TIME(0, 0, 0), PACK_DATE(1582, 10, 15), &seconds, &julian, &err);
    check("change day 1582-10-15 gives Friday", (julian + 2UL) % 7UL, 5UL);

    // The Julian calendar runs right before it: 1582-10-04 is the day BEFORE 1582-10-15, the day
    // numbers differ by one although the date jumps ten days (the second calculation branch).
    {
        Q9_u32 before, after;

        Q9M_ProcJulian(PACK_TIME(0, 0, 0), PACK_DATE(1582, 10, 4), &seconds, &before, &err);
        Q9M_ProcJulian(PACK_TIME(0, 0, 0), PACK_DATE(1582, 10, 15), &seconds, &after, &err);
        check("1582-10-04 and 1582-10-15 are consecutive days",
              after - before, 1UL);
    }

    // Time fields: 00hhmmss -> seconds since midnight.
    Q9M_ProcJulian(PACK_TIME(13, 45, 30), PACK_DATE(1970, 1, 1), &seconds, &julian, &err);
    check("Q$Julian converts 13:45:30 to seconds", seconds,
          13UL * 3600UL + 45UL * 60UL + 30UL);

    Q9M_ProcJulian(PACK_TIME(23, 59, 59), PACK_DATE(1970, 1, 1), &seconds, &julian, &err);
    check("Q$Julian converts 23:59:59 to seconds", seconds, 86399UL);

    // Invalid input.
    err = 0;
    check("Q$Julian refuses hour 24",
          (Q9_u32)Q9M_ProcJulian(PACK_TIME(24, 0, 0), PACK_DATE(1970, 1, 1),
                                 &seconds, &julian, &err), 0);
    check("Q$Julian reports $D2", (Q9_u32)err, Q9M_E_BPADDR);

    err = 0;
    check("Q$Julian refuses month 0",
          (Q9_u32)Q9M_ProcJulian(PACK_TIME(0, 0, 0), PACK_DATE(1970, 0, 1),
                                 &seconds, &julian, &err), 0);
    err = 0;
    check("Q$Julian refuses month 13",
          (Q9_u32)Q9M_ProcJulian(PACK_TIME(0, 0, 0), PACK_DATE(1970, 13, 1),
                                 &seconds, &julian, &err), 0);
    err = 0;
    check("Q$Julian refuses day 0",
          (Q9_u32)Q9M_ProcJulian(PACK_TIME(0, 0, 0), PACK_DATE(1970, 1, 0),
                                 &seconds, &julian, &err), 0);

    // Q$Gregor is the inverse of Q$Julian: every day from 1582-10-15 to 2200-12-31 must convert
    // there and back without loss.
    {
        Q9_u32 j;
        Q9_u32 mismatches = 0;
        Q9_u32 firstJ, lastJ;

        Q9M_ProcJulian(PACK_TIME(0, 0, 0), PACK_DATE(1582, 10, 15), &seconds, &firstJ, &err);
        Q9M_ProcJulian(PACK_TIME(0, 0, 0), PACK_DATE(2200, 12, 31), &seconds, &lastJ, &err);

        for (j = firstJ; j <= lastJ; ++j) {
            Q9_u32 backJ;

            if (!Q9M_ProcGregor(0, j, &packedTime, &packedDate, &err)) {
                mismatches++;
                continue;
            }
            if (!Q9M_ProcJulian(PACK_TIME(0, 0, 0), packedDate, &seconds, &backJ, &err) ||
                backJ != j) {
                mismatches++;
            }
        }
        check("Q$Gregor is exactly the inverse of Q$Julian over 1582-2200",
              mismatches, 0);
        // Make sure the loop really ran: 1582-10-15 to 2200-12-31 are about 618 * 365.2425 days.
        check("all days were really checked", lastJ - firstJ + 1UL, 225798UL);
    }

    // Single values in the reverse direction, against the same anchors.
    err = 0xFFFF;
    check("Q$Gregor accepts JULBASE",
          (Q9_u32)Q9M_ProcGregor(0, 2440587UL, &packedTime, &packedDate, &err), 1);
    check("Q$Gregor gives 1970-01-01 for it", packedDate, PACK_DATE(1970, 1, 1));
    check("Q$Gregor gives 00:00:00 for it", packedTime, PACK_TIME(0, 0, 0));

    Q9M_ProcGregor(13UL * 3600UL + 45UL * 60UL + 30UL, 2440587UL,
                   &packedTime, &packedDate, &err);
    check("Q$Gregor converts seconds back to 13:45:30", packedTime,
          PACK_TIME(13, 45, 30));

    Q9M_ProcGregor(86399UL, 2440587UL, &packedTime, &packedDate, &err);
    check("Q$Gregor converts 86399 seconds back to 23:59:59", packedTime,
          PACK_TIME(23, 59, 59));

    err = 0;
    check("Q$Gregor refuses seconds from the end of the day",
          (Q9_u32)Q9M_ProcGregor(86400UL, 2440587UL, &packedTime, &packedDate, &err), 0);
    check("Q$Gregor reports $D2", (Q9_u32)err, Q9M_E_BPADDR);

    err = 0;
    check("Q$Gregor refuses day number 0",
          (Q9_u32)Q9M_ProcGregor(0, 0, &packedTime, &packedDate, &err), 0);

    // The scratch bridges: both cells are input and output; the assembler reads success as the
    // low word of a 32-bit cell.
    Q9M_SetU32(Q9M_DATE_SCRATCH_TIME, PACK_TIME(12, 0, 0));
    Q9M_SetU32(Q9M_DATE_SCRATCH_DATE, PACK_DATE(1970, 1, 1));
    Q9M_SysJulianImpl();
    check("Q$Julian bridge reports success in full cell width",
          Q9M_GetU32(Q9M_DATE_SCRATCH_SUCCESS), 1);
    check("Q$Julian bridge replaces the time cell by seconds",
          Q9M_GetU32(Q9M_DATE_SCRATCH_TIME), 12UL * 3600UL);
    check("Q$Julian bridge replaces the date cell by the day number",
          Q9M_GetU32(Q9M_DATE_SCRATCH_DATE), 2440587UL);

    // Straight on with Q$Gregor: the bridge must restore the start values from its own result.
    Q9M_SysGregorImpl();
    check("Q$Gregor bridge reports success in full cell width",
          Q9M_GetU32(Q9M_DATE_SCRATCH_SUCCESS), 1);
    check("Q$Gregor bridge restores the start time",
          Q9M_GetU32(Q9M_DATE_SCRATCH_TIME), PACK_TIME(12, 0, 0));
    check("Q$Gregor bridge restores the start date",
          Q9M_GetU32(Q9M_DATE_SCRATCH_DATE), PACK_DATE(1970, 1, 1));

    Q9M_SetU32(Q9M_DATE_SCRATCH_TIME, PACK_TIME(24, 0, 0));
    Q9M_SetU32(Q9M_DATE_SCRATCH_DATE, PACK_DATE(1970, 1, 1));
    Q9M_SysJulianImpl();
    check("Q$Julian bridge reports an invalid time as failure",
          Q9M_GetU32(Q9M_DATE_SCRATCH_SUCCESS), 0);
    check("Q$Julian bridge stores $D2 in full cell width",
          Q9M_GetU32(Q9M_DATE_SCRATCH_ERROR), Q9M_E_BPADDR);

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
