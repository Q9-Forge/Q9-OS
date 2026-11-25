//-------------------------------------------------------------------------------------------------
// File:         q9m68k_date.c
//
// Description:  Date conversion: Q$Julian (callcode $20) and Q$Gregor (callcode $54). Both are
//               pure arithmetic (no clock, no process state) and fully testable on the host.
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
//
// Q$Julian  in:  D0.l = time (00hhmmss), D1.l = date (yyyymmdd)
//           out: D0.l = seconds since midnight, D1.l = julian day number
// Q$Gregor  in:  D0.l = seconds since midnight, D1.l = julian day number
//           out: D0.l = time (00hhmmss), D1.l = date (yyyymmdd)
//
// Encoding: the date is a set of fields, not a decimal number: year in the high word, then one
// byte month and one byte day. The time has a zero high byte, then hour, minute, second.
//
// Day numbers count from midnight, so they are one below the astronomical julian day number
// (which counts from noon): 1 Jan 1970 is 2440587. The weekday is (day number + 2) mod 7,
// 0 = Sunday. The gregorian calendar starts on 15 Oct 1582; earlier dates use the julian leap
// year rule.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;

// Scratch cells shared by both calls (after the Q$GPrDsc block at $1918..$1928). Both fields
// are input and output.
#ifndef Q9M_DATE_SCRATCH_TIME
#define Q9M_DATE_SCRATCH_TIME    0x1930UL // Q9_u32: D0.l in/out
#endif
#ifndef Q9M_DATE_SCRATCH_DATE
#define Q9M_DATE_SCRATCH_DATE    0x1934UL // Q9_u32: D1.l in/out
#endif
#ifndef Q9M_DATE_SCRATCH_ERROR
#define Q9M_DATE_SCRATCH_ERROR   0x1938UL // Q9_u32: D1.w out on error
#endif
#ifndef Q9M_DATE_SCRATCH_SUCCESS
#define Q9M_DATE_SCRATCH_SUCCESS 0x193CUL // Q9_u32: 0/1
#endif

#define Q9M_E_BPADDR 0x00D2U // bad parameter or address

// First gregorian day as a Q9 day number; selects the branch in Q9M_DateFromJulian.
#define Q9M_JULIAN_GREGORIAN_START 2299160UL

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_DateIsGregorian
// Description:  Tells whether a date falls under the gregorian calendar.
// Parameter:    Q9_u32 year, month, day          calendar date
// Return:       int                              1 if gregorian, else 0
//-------------------------------------------------------------------------------------------------
static int Q9M_DateIsGregorian(Q9_u32 year, Q9_u32 month, Q9_u32 day)
{
    if (year != 1582)
        return year > 1582;
    if (month != 10)
        return month > 10;
    return day >= 15;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_JulianFromDate
// Description:  Calendar date to day number (integer day count formula, minus one for the
//               midnight-based count).
// Parameter:    Q9_u32 year, month, day          calendar date
// Return:       Q9_u32                           day number, 0 for an invalid date
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_JulianFromDate(Q9_u32 year, Q9_u32 month, Q9_u32 day)
{
    Q9_u32 a, y, m;

    if (month < 1 || month > 12 || day < 1 || day > 31)
        return 0;

    a = (14UL - month) / 12UL;
    y = year + 4800UL - a;
    m = month + 12UL * a - 3UL;

    if (Q9M_DateIsGregorian(year, month, day)) {
        return day + (153UL * m + 2UL) / 5UL + 365UL * y
               + y / 4UL - y / 100UL + y / 400UL - 32045UL - 1UL;
    }
    return day + (153UL * m + 2UL) / 5UL + 365UL * y
           + y / 4UL - 32083UL - 1UL;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_DateFromJulian
// Description:  Day number to calendar date (inverse of Q9M_JulianFromDate).
// Parameter:    Q9_u32 julian                    day number
//               Q9_u32 *outYear, *outMonth, *outDay   receive the date
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_DateFromJulian(Q9_u32 julian, Q9_u32 *outYear, Q9_u32 *outMonth,
                        Q9_u32 *outDay)
{
    Q9_u32 l, n, i, j, k;

    julian += 1UL;   // back to the astronomical day number

    if (julian >= Q9M_JULIAN_GREGORIAN_START + 1UL) {
        l = julian + 68569UL;
        n = (4UL * l) / 146097UL;
        l = l - (146097UL * n + 3UL) / 4UL;
        i = (4000UL * (l + 1UL)) / 1461001UL;
        l = l - (1461UL * i) / 4UL + 31UL;
        j = (80UL * l) / 2447UL;
        *outDay = l - (2447UL * j) / 80UL;
        l = j / 11UL;
        *outMonth = j + 2UL - 12UL * l;
        *outYear = 100UL * (n - 49UL) + i + l;
        return;
    }

    j = julian + 1402UL;
    k = (j - 1UL) / 1461UL;
    l = j - 1461UL * k;
    n = (l - 1UL) / 365UL - l / 1461UL;
    i = l - 365UL * n + 30UL;
    j = (80UL * i) / 2447UL;
    *outDay = i - (2447UL * j) / 80UL;
    i = j / 11UL;
    *outMonth = j + 2UL - 12UL * i;
    *outYear = 4UL * k + n + i - 4716UL;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcJulian
// Description:  Q$Julian: packed time and date to seconds and day number.
// Parameter:    Q9_u32 packedTime                00hhmmss
//               Q9_u32 packedDate                yyyymmdd
//               Q9_u32 *outSeconds               receives the seconds since midnight
//               Q9_u32 *outJulian                receives the day number
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcJulian(Q9_u32 packedTime, Q9_u32 packedDate,
                   Q9_u32 *outSeconds, Q9_u32 *outJulian, Q9_u16 *outError)
{
    Q9_u32 year  = (packedDate >> 16) & 0xFFFFUL;
    Q9_u32 month = (packedDate >> 8) & 0xFFUL;
    Q9_u32 day   = packedDate & 0xFFUL;
    Q9_u32 hour  = (packedTime >> 16) & 0xFFUL;
    Q9_u32 min   = (packedTime >> 8) & 0xFFUL;
    Q9_u32 sec   = packedTime & 0xFFUL;
    Q9_u32 julian;

    *outError = 0;
    *outSeconds = 0;
    *outJulian = 0;

    if (hour > 23 || min > 59 || sec > 59) {
        *outError = Q9M_E_BPADDR;
        return 0;
    }

    julian = Q9M_JulianFromDate(year, month, day);
    if (julian == 0) {
        *outError = Q9M_E_BPADDR;
        return 0;
    }

    *outSeconds = hour * 3600UL + min * 60UL + sec;
    *outJulian = julian;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcGregor
// Description:  Q$Gregor: seconds and day number to packed time and date.
// Parameter:    Q9_u32 seconds                   seconds since midnight
//               Q9_u32 julian                    day number
//               Q9_u32 *outTime                  receives 00hhmmss
//               Q9_u32 *outDate                  receives yyyymmdd
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcGregor(Q9_u32 seconds, Q9_u32 julian,
                   Q9_u32 *outTime, Q9_u32 *outDate, Q9_u16 *outError)
{
    Q9_u32 year, month, day;

    *outError = 0;
    *outTime = 0;
    *outDate = 0;

    if (julian == 0 || seconds >= 24UL * 3600UL) {
        *outError = Q9M_E_BPADDR;
        return 0;
    }

    Q9M_DateFromJulian(julian, &year, &month, &day);

    *outTime = ((seconds / 3600UL) << 16) |
               (((seconds / 60UL) % 60UL) << 8) |
               (seconds % 60UL);
    *outDate = (year << 16) | (month << 8) | day;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysJulianImpl / Q9M_SysGregorImpl
// Description:  Bridges from the assembler entries through the scratch cells.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysJulianImpl(void)
{
    Q9_u32 seconds = 0, julian = 0;
    Q9_u16 err = 0;

    if (Q9M_ProcJulian(Q9M_GetU32(Q9M_DATE_SCRATCH_TIME),
                       Q9M_GetU32(Q9M_DATE_SCRATCH_DATE),
                       &seconds, &julian, &err)) {
        Q9M_SetU32(Q9M_DATE_SCRATCH_TIME, seconds);
        Q9M_SetU32(Q9M_DATE_SCRATCH_DATE, julian);
        Q9M_SetU32(Q9M_DATE_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_DATE_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_DATE_SCRATCH_SUCCESS, 0UL);
    }
}

void Q9M_SysGregorImpl(void)
{
    Q9_u32 packedTime = 0, packedDate = 0;
    Q9_u16 err = 0;

    if (Q9M_ProcGregor(Q9M_GetU32(Q9M_DATE_SCRATCH_TIME),
                       Q9M_GetU32(Q9M_DATE_SCRATCH_DATE),
                       &packedTime, &packedDate, &err)) {
        Q9M_SetU32(Q9M_DATE_SCRATCH_TIME, packedTime);
        Q9M_SetU32(Q9M_DATE_SCRATCH_DATE, packedDate);
        Q9M_SetU32(Q9M_DATE_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_DATE_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_DATE_SCRATCH_SUCCESS, 0UL);
    }
}
