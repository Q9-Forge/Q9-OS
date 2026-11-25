//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_clock.c
//
// Description:  Host test of the system clock, Q$STime and Q$Time (q9m68k_clock.c). The kernel
//               cells ($1B20..) point to a test array here (Q9_u32 has 8 bytes on this host, and
//               $1B20 cannot be accessed).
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

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;

static unsigned char g_cells[0x400];

#define CELL(off) ((unsigned long)(g_cells + (off)))

#define Q9M_CLOCK_DAY   CELL(0x000)
#define Q9M_CLOCK_SEC   CELL(0x020)
#define Q9M_CLOCK_TICK  CELL(0x040)
#define Q9M_CLOCK_VALID CELL(0x060)

#define Q9M_STIME_SCRATCH_TIME    CELL(0x080)
#define Q9M_STIME_SCRATCH_DATE    CELL(0x0A0)
#define Q9M_STIME_SCRATCH_ERROR   CELL(0x0C0)
#define Q9M_STIME_SCRATCH_SUCCESS CELL(0x0E0)

#define Q9M_TIME_SCRATCH_FORMAT   CELL(0x100)
#define Q9M_TIME_SCRATCH_WDAY     CELL(0x120)
#define Q9M_TIME_SCRATCH_TICKS    CELL(0x140)
#define Q9M_TIME_SCRATCH_ERROR    CELL(0x160)
#define Q9M_TIME_SCRATCH_SUCCESS  CELL(0x180)

// Replacement RTC. Q9M_RtcRead/-Fields live in q9m68k_alarm.c; stubs here so this suite does
// not need the alarm code.
static unsigned long g_rtcYear = 2026, g_rtcMonth = 9, g_rtcDay = 18;
static unsigned long g_rtcHour = 12, g_rtcMin = 34, g_rtcSec = 56;
static int g_rtcReads;

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_RtcReadFields
// Description:  Stub: returns the replacement RTC fields.
// Parameter:    Q9_u32 *y
//               Q9_u32 *mo
//               Q9_u32 *d
//               Q9_u32 *h
//               Q9_u32 *mi
//               Q9_u32 *s
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_RtcReadFields(Q9_u32 *y, Q9_u32 *mo, Q9_u32 *d,
                       Q9_u32 *h, Q9_u32 *mi, Q9_u32 *s)
{
    g_rtcReads++;
    *y = g_rtcYear; *mo = g_rtcMonth; *d = g_rtcDay;
    *h = g_rtcHour; *mi = g_rtcMin;   *s = g_rtcSec;
}

extern Q9_u32 Q9M_JulianFromDate(Q9_u32 year, Q9_u32 month, Q9_u32 day);

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_RtcRead
// Description:  Stub: replacement RTC as day number and seconds.
// Parameter:    Q9_u32 *outDay
//               Q9_u32 *outSeconds
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_RtcRead(Q9_u32 *outDay, Q9_u32 *outSeconds)
{
    Q9_u32 y, mo, d, h, mi, s;
    Q9M_RtcReadFields(&y, &mo, &d, &h, &mi, &s);
    *outDay = Q9M_JulianFromDate(y, mo, d);
    *outSeconds = h * 3600UL + mi * 60UL + s;
}

// Order on purpose: q9m68k_date.c brings the cell accessors, q9m68k_clock.c reuses them. The
// test checks against the REAL date conversion, not a copy of it.
#include "q9m68k_date.c"
#define Q9M_CELL_ACCESSORS_PROVIDED 1
#include "q9m68k_clock.c"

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
    if (got == want) {
        printf("[OK]   %-62s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-62s = %lu (expected %lu)\n", label,
               (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     reset
// Description:  Clears the cells and restores the replacement RTC.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void reset(void)
{
    memset(g_cells, 0, sizeof g_cells);
    g_rtcReads = 0;
    g_rtcYear = 2026; g_rtcMonth = 9; g_rtcDay = 18;
    g_rtcHour = 12; g_rtcMin = 34; g_rtcSec = 56;
}

// Field coded values as they come in the registers.
#define DATE(y, m, d) (((Q9_u32)(y) << 16) | ((Q9_u32)(m) << 8) | (Q9_u32)(d))
#define TIME(h, m, s) (((Q9_u32)(h) << 16) | ((Q9_u32)(m) << 8) | (Q9_u32)(s))

//-------------------------------------------------------------------------------------------------
// Function:     tickTimes
// Description:  Runs n clock ticks.
// Parameter:    unsigned long n
// Return:       void
//-------------------------------------------------------------------------------------------------
static void tickTimes(unsigned long n)
{
    unsigned long i;
    for (i = 0; i < n; i++)
        (void)Q9M_ClockTick();
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9_u32 day = 0, sec = 0;
    Q9_u32 jdStart;

    printf("== System clock and Q$STime ==\n");

    // Cold start: the clock takes the hardware value at the first read and runs on by itself.
    reset();
    check("before the first read the clock counts as not set",
          Q9M_GetU32(Q9M_CLOCK_VALID), 0);
    Q9M_ClockRead(&day, &sec);
    check("the first read takes the RTC day",
          day, Q9M_JulianFromDate(2026, 9, 18));
    check("and the RTC time", sec, 12UL * 3600UL + 34UL * 60UL + 56UL);
    check("afterwards it counts as set", Q9M_GetU32(Q9M_CLOCK_VALID), 1);
    check("and the hardware was read exactly once",
          (Q9_u32)g_rtcReads, 1);

    // From now on time runs in software; a drifting hardware clock must not overwrite it.
    g_rtcYear = 1999; g_rtcMonth = 1; g_rtcDay = 1;
    Q9M_ClockRead(&day, &sec);
    check("further reads do not touch the hardware",
          (Q9_u32)g_rtcReads, 1);
    check("and keep returning the software value",
          day, Q9M_JulianFromDate(2026, 9, 18));

    // The tick counter
    reset();
    Q9M_ClockSet(5000, 100);
    check("setting sets the day", Q9M_GetU32(Q9M_CLOCK_DAY), 5000);
    check("and the second", Q9M_GetU32(Q9M_CLOCK_SEC), 100);
    check("and restarts the second fraction",
          Q9M_GetU32(Q9M_CLOCK_TICK), 0);

    tickTimes(99);
    check("99 ticks are no second yet", Q9M_GetU32(Q9M_CLOCK_SEC), 100);
    check("but they are in the fraction", Q9M_GetU32(Q9M_CLOCK_TICK), 99);
    check("the 100th tick completes the second", Q9M_ClockTick(), 1);
    check("the second has advanced", Q9M_GetU32(Q9M_CLOCK_SEC), 101);
    check("and the fraction starts again", Q9M_GetU32(Q9M_CLOCK_TICK), 0);

    // A full day: the transition that matters.
    reset();
    Q9M_ClockSet(5000, 86399);
    tickTimes(100);
    check("the last second of the day rolls over to the next day",
          Q9M_GetU32(Q9M_CLOCK_DAY), 5001);
    check("and the time starts at midnight",
          Q9M_GetU32(Q9M_CLOCK_SEC), 0);

    // A clock that was never set must not count from 0 (an invented moment, not an unknown one).
    reset();
    tickTimes(500);
    check("a clock that is not set does not count", Q9M_GetU32(Q9M_CLOCK_SEC), 0);
    check("and stays not set", Q9M_GetU32(Q9M_CLOCK_VALID), 0);
    check("and did not read the hardware", (Q9_u32)g_rtcReads, 0);

    // Q$STime through the bridge
    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(2001, 2, 3));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(4, 5, 6));
    Q9M_SysSTimeImpl();
    check("Q$STime accepts date and time",
          Q9M_GetU32(Q9M_STIME_SCRATCH_SUCCESS), 1);
    check("and converts the date to the day number",
          Q9M_GetU32(Q9M_CLOCK_DAY), Q9M_JulianFromDate(2001, 2, 3));
    check("and the time to seconds",
          Q9M_GetU32(Q9M_CLOCK_SEC), 4UL * 3600UL + 5UL * 60UL + 6UL);
    check("the hardware stays untouched", (Q9_u32)g_rtcReads, 0);

    // What was set must come back: the reason to keep the clock in software.
    Q9M_ClockRead(&day, &sec);
    check("and a following read returns exactly that",
          day, Q9M_JulianFromDate(2001, 2, 3));
    check("the time too", sec, 4UL * 3600UL + 5UL * 60UL + 6UL);

    // The set clock runs on.
    jdStart = Q9M_GetU32(Q9M_CLOCK_DAY);
    tickTimes(100UL * 60UL);
    Q9M_ClockRead(&day, &sec);
    check("after a minute of ticks it is one minute further",
          sec, 4UL * 3600UL + 6UL * 60UL + 6UL);
    check("on the same day", day, jdStart);

    // Month field 0: date and time from the hardware
    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(0, 0, 0));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(0, 0, 0));
    Q9M_SysSTimeImpl();
    check("month field 0 takes the hardware value",
          Q9M_GetU32(Q9M_STIME_SCRATCH_SUCCESS), 1);
    check("with the date of the clock",
          Q9M_GetU32(Q9M_CLOCK_DAY), Q9M_JulianFromDate(2026, 9, 18));
    check("and its time: the given one is dropped",
          Q9M_GetU32(Q9M_CLOCK_SEC), 12UL * 3600UL + 34UL * 60UL + 56UL);

    // The caller supplies the century: a clock that stores only two digits would give a date
    // from the wrong epoch after the century change.
    reset();
    g_rtcYear = 2003;  // the hardware knows only "03"
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(2100, 0, 0));
    Q9M_SysSTimeImpl();
    check("a given year supplies the century",
          Q9M_GetU32(Q9M_CLOCK_DAY), Q9M_JulianFromDate(2103, 9, 18));

    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(0, 0, 0));
    Q9M_SysSTimeImpl();
    check("without a given year the clock's year stays",
          Q9M_GetU32(Q9M_CLOCK_DAY), Q9M_JulianFromDate(2026, 9, 18));

    // Refusals
    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(2026, 13, 1));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(0, 0, 0));
    Q9M_SysSTimeImpl();
    check("month 13 is refused",
          Q9M_GetU32(Q9M_STIME_SCRATCH_SUCCESS), 0);
    check("with $D2", Q9M_GetU32(Q9M_STIME_SCRATCH_ERROR), 0xD2);
    check("and the clock stays not set", Q9M_GetU32(Q9M_CLOCK_VALID), 0);

    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(2026, 9, 18));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(25, 0, 0));
    Q9M_SysSTimeImpl();
    check("hour 25 is refused",
          Q9M_GetU32(Q9M_STIME_SCRATCH_SUCCESS), 0);

    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(2026, 9, 18));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(0, 60, 0));
    Q9M_SysSTimeImpl();
    check("minute 60 is refused",
          Q9M_GetU32(Q9M_STIME_SCRATCH_SUCCESS), 0);

    // Limit, on purpose: a day that does not exist in the month is NOT refused but carried on by
    // the Julian formula (September 31 gives October 1). Only month 1-12 and day 1-31 are
    // checked; date and time are not checked for validity beyond that.
    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(2026, 9, 31));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(0, 0, 0));
    Q9M_SysSTimeImpl();
    check("September 31 is accepted",
          Q9M_GetU32(Q9M_STIME_SCRATCH_SUCCESS), 1);
    check("and carried on to October 1",
          Q9M_GetU32(Q9M_CLOCK_DAY), Q9M_JulianFromDate(2026, 10, 1));

    // Midnight and the last second of the day are valid.
    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(2026, 9, 18));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(0, 0, 0));
    Q9M_SysSTimeImpl();
    check("midnight is valid", Q9M_GetU32(Q9M_STIME_SCRATCH_SUCCESS), 1);
    check("and gives second 0", Q9M_GetU32(Q9M_CLOCK_SEC), 0);

    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(2026, 9, 18));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(23, 59, 59));
    Q9M_SysSTimeImpl();
    check("23:59:59 is valid", Q9M_GetU32(Q9M_STIME_SCRATCH_SUCCESS), 1);
    check("and gives the last second of the day",
          Q9M_GetU32(Q9M_CLOCK_SEC), 86399);

    // Q$Time through the bridge: the way back
    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(2026, 9, 18));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(12, 34, 56));
    Q9M_SysSTimeImpl();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, 0);
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, 0);
    Q9M_SysTimeImpl();
    check("Q$Time returns the set date field coded",
          Q9M_GetU32(Q9M_STIME_SCRATCH_DATE), DATE(2026, 9, 18));
    check("and the set time likewise",
          Q9M_GetU32(Q9M_STIME_SCRATCH_TIME), TIME(12, 34, 56));
    check("and does not read the hardware for it", (Q9_u32)g_rtcReads, 0);

    // The point of it all: what Q$STime sets, Q$Time must return.
    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(1999, 12, 31));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(23, 59, 59));
    Q9M_SysSTimeImpl();
    tickTimes(100);  // one second later
    Q9M_SysTimeImpl();
    check("one second after New Year's Eve is New Year",
          Q9M_GetU32(Q9M_STIME_SCRATCH_DATE), DATE(2000, 1, 1));
    check("at midnight",
          Q9M_GetU32(Q9M_STIME_SCRATCH_TIME), TIME(0, 0, 0));

    // Q$Time format words 0..3, day of week, ticks, errors
    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(2026, 9, 18));  // 2026-09-18 was a Friday
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(12, 34, 56));
    Q9M_SysSTimeImpl();
    tickTimes(42);  // 42 ticks after the full second

    // Format 0: Gregorian, no ticks
    Q9M_SetU32(Q9M_TIME_SCRATCH_FORMAT, 0UL);
    Q9M_SetU32(Q9M_TIME_SCRATCH_TICKS, 0xAAAAAAAAUL);
    Q9M_SysTimeImpl();
    check("format 0 success", Q9M_GetU32(Q9M_TIME_SCRATCH_SUCCESS), 1UL);
    check("format 0 Gregorian date",
          Q9M_GetU32(Q9M_STIME_SCRATCH_DATE), DATE(2026, 9, 18));
    check("format 0 Gregorian time",
          Q9M_GetU32(Q9M_STIME_SCRATCH_TIME), TIME(12, 34, 56));
    check("format 0 day of week Friday = 5",
          Q9M_GetU32(Q9M_TIME_SCRATCH_WDAY), 5UL);
    check("format 0 ticks untouched",
          Q9M_GetU32(Q9M_TIME_SCRATCH_TICKS), 0xAAAAAAAAUL);

    // Format 1: Julian, no ticks
    Q9M_SetU32(Q9M_TIME_SCRATCH_FORMAT, 1UL);
    Q9M_SetU32(Q9M_TIME_SCRATCH_TICKS, 0x55555555UL);
    Q9M_SysTimeImpl();
    check("format 1 success", Q9M_GetU32(Q9M_TIME_SCRATCH_SUCCESS), 1UL);
    check("format 1 Julian date",
          Q9M_GetU32(Q9M_STIME_SCRATCH_DATE), Q9M_JulianFromDate(2026, 9, 18));
    check("format 1 seconds since midnight",
          Q9M_GetU32(Q9M_STIME_SCRATCH_TIME), 12UL * 3600UL + 34UL * 60UL + 56UL);
    check("format 1 day of week Friday = 5",
          Q9M_GetU32(Q9M_TIME_SCRATCH_WDAY), 5UL);
    check("format 1 ticks untouched",
          Q9M_GetU32(Q9M_TIME_SCRATCH_TICKS), 0x55555555UL);

    // Format 2: Gregorian with ticks
    Q9M_SetU32(Q9M_TIME_SCRATCH_FORMAT, 2UL);
    Q9M_SysTimeImpl();
    check("format 2 success", Q9M_GetU32(Q9M_TIME_SCRATCH_SUCCESS), 1UL);
    check("format 2 Gregorian date",
          Q9M_GetU32(Q9M_STIME_SCRATCH_DATE), DATE(2026, 9, 18));
    check("format 2 Gregorian time",
          Q9M_GetU32(Q9M_STIME_SCRATCH_TIME), TIME(12, 34, 56));
    check("format 2 ticks (100 per s, 42 ticks)",
          Q9M_GetU32(Q9M_TIME_SCRATCH_TICKS), (100UL << 16) | 42UL);
    check("format 2 day of week Friday = 5",
          Q9M_GetU32(Q9M_TIME_SCRATCH_WDAY), 5UL);

    // Format 3: Julian with ticks
    Q9M_SetU32(Q9M_TIME_SCRATCH_FORMAT, 3UL);
    Q9M_SysTimeImpl();
    check("format 3 success", Q9M_GetU32(Q9M_TIME_SCRATCH_SUCCESS), 1UL);
    check("format 3 Julian date",
          Q9M_GetU32(Q9M_STIME_SCRATCH_DATE), Q9M_JulianFromDate(2026, 9, 18));
    check("format 3 seconds since midnight",
          Q9M_GetU32(Q9M_STIME_SCRATCH_TIME), 12UL * 3600UL + 34UL * 60UL + 56UL);
    check("format 3 ticks (100 per s, 42 ticks)",
          Q9M_GetU32(Q9M_TIME_SCRATCH_TICKS), (100UL << 16) | 42UL);
    check("format 3 day of week Friday = 5",
          Q9M_GetU32(Q9M_TIME_SCRATCH_WDAY), 5UL);

    // Format 4: invalid -> $E1
    Q9M_SetU32(Q9M_TIME_SCRATCH_FORMAT, 4UL);
    Q9M_SysTimeImpl();
    check("format 4 failure (success = 0)",
          Q9M_GetU32(Q9M_TIME_SCRATCH_SUCCESS), 0UL);
    check("format 4 error $E1",
          Q9M_GetU32(Q9M_TIME_SCRATCH_ERROR), 0x00E1UL);

    // Format 0xFFFF: invalid -> $E1
    Q9M_SetU32(Q9M_TIME_SCRATCH_FORMAT, 0xFFFFUL);
    Q9M_SysTimeImpl();
    check("format 0xFFFF failure",
          Q9M_GetU32(Q9M_TIME_SCRATCH_SUCCESS), 0UL);
    check("format 0xFFFF error $E1",
          Q9M_GetU32(Q9M_TIME_SCRATCH_ERROR), 0x00E1UL);

    // Day of week: 1970-01-01 Thursday = 4, 2000-01-01 Saturday = 6, 2026-11-08 Sunday = 0,
    // 2026-11-09 Monday = 1.
    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(1970, 1, 1));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(0, 0, 0));
    Q9M_SysSTimeImpl();
    Q9M_SetU32(Q9M_TIME_SCRATCH_FORMAT, 0UL);
    Q9M_SysTimeImpl();
    check("1970-01-01 is a Thursday = 4",
          Q9M_GetU32(Q9M_TIME_SCRATCH_WDAY), 4UL);

    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(2000, 1, 1));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(0, 0, 0));
    Q9M_SysSTimeImpl();
    Q9M_SetU32(Q9M_TIME_SCRATCH_FORMAT, 0UL);
    Q9M_SysTimeImpl();
    check("2000-01-01 is a Saturday = 6",
          Q9M_GetU32(Q9M_TIME_SCRATCH_WDAY), 6UL);

    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(2026, 11, 8));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(0, 0, 0));
    Q9M_SysSTimeImpl();
    Q9M_SetU32(Q9M_TIME_SCRATCH_FORMAT, 0UL);
    Q9M_SysTimeImpl();
    check("2026-11-08 is a Sunday = 0",
          Q9M_GetU32(Q9M_TIME_SCRATCH_WDAY), 0UL);

    reset();
    Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, DATE(2026, 11, 9));
    Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, TIME(0, 0, 0));
    Q9M_SysSTimeImpl();
    Q9M_SetU32(Q9M_TIME_SCRATCH_FORMAT, 0UL);
    Q9M_SysTimeImpl();
    check("2026-11-09 is a Monday = 1",
          Q9M_GetU32(Q9M_TIME_SCRATCH_WDAY), 1UL);

    printf("\n%s\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED");
    return failures ? 1 : 0;
}
