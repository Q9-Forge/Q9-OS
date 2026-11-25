//-------------------------------------------------------------------------------------------------
// File:         q9m68k_clock.c
//
// Description:  System clock kept in software, Q$Time (callcode $15) and Q$STime (callcode $16).
//               The hardware clock only supplies the start value: the first read takes the RTC
//               state, from then on the timer interrupt counts. Otherwise a time set with
//               Q$STime would be lost at the next Q$Time.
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
// Q$STime   in:  D0.l = time (00hhmmss), D1.l = date (yyyymmdd), one byte per field, year in
//                the high word
//           out: nothing; error: carry set, D1.w = error number
//
// - Inside, date and time are a day number plus seconds since midnight (the form absolute
//   alarms use; a day change is no special case). The field encoding exists only at the bridge.
// - Month 0 in Q$STime: date and time come from the hardware clock; a year given by the caller
//   supplies the century, which the RTC72421 does not store.
// - There is no loadable clock module: the timer interrupt runs from boot on
//   (Q9M_TimerIRQHandler), so Q$STime only sets the clock.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;

extern Q9_u32 Q9M_JulianFromDate(Q9_u32 year, Q9_u32 month, Q9_u32 day); // q9m68k_date.c
extern void   Q9M_DateFromJulian(Q9_u32 julian, Q9_u32 *outYear,
                                 Q9_u32 *outMonth, Q9_u32 *outDay);      // q9m68k_date.c
extern void   Q9M_RtcRead(Q9_u32 *outDay, Q9_u32 *outSeconds);           // q9m68k_alarm.c
extern void   Q9M_RtcReadFields(Q9_u32 *outYear, Q9_u32 *outMonth, Q9_u32 *outDay,
                                Q9_u32 *outHour, Q9_u32 *outMin, Q9_u32 *outSec);

#ifndef Q9M_E_BPADDR
#define Q9M_E_BPADDR 0xD2U
#endif

#ifndef Q9M_ERR_PARAM
#define Q9M_ERR_PARAM 0x00E1UL
#endif

// 100 ticks per second, the same timer interrupt as q9m68k_procsleep.c.
#ifndef Q9M_TICKS_PER_SEC
#define Q9M_TICKS_PER_SEC 100UL
#endif

#define Q9M_SECS_PER_DAY 86400UL

// Clock cells, after the Q$Alarm scratch block ($1B00..$1B1B) with some distance (see the
// scratch block in q9m68k_alarm.c).
#ifndef Q9M_CLOCK_DAY
#define Q9M_CLOCK_DAY   0x1B20UL // Q9_u32: day number
#define Q9M_CLOCK_SEC   0x1B24UL // Q9_u32: seconds since midnight
#define Q9M_CLOCK_TICK  0x1B28UL // Q9_u32: ticks within the second
#define Q9M_CLOCK_VALID 0x1B2CUL // Q9_u32: 0 = never set
#endif

// Scratch cells for Q$STime.
#ifndef Q9M_STIME_SCRATCH_TIME
#define Q9M_STIME_SCRATCH_TIME    0x1B30UL // Q9_u32: D0.l in
#define Q9M_STIME_SCRATCH_DATE    0x1B34UL // Q9_u32: D1.l in
#define Q9M_STIME_SCRATCH_ERROR   0x1B38UL // Q9_u32: D1.w out on error
#define Q9M_STIME_SCRATCH_SUCCESS 0x1B3CUL // Q9_u32: 0/1
#endif

// Scratch cells for the format word of Q$Time.
#ifndef Q9M_TIME_SCRATCH_FORMAT
#define Q9M_TIME_SCRATCH_FORMAT   0x2560UL // Q9_u32: D0.w in
#define Q9M_TIME_SCRATCH_WDAY     0x2564UL // Q9_u32: D2.w out
#define Q9M_TIME_SCRATCH_TICKS    0x2568UL // Q9_u32: D3.l out
#define Q9M_TIME_SCRATCH_ERROR    0x256CUL // Q9_u32: D1.w out on error
#define Q9M_TIME_SCRATCH_SUCCESS  0x2570UL // Q9_u32: 0/1
#endif

// Host tests that put several kernel files into one translation unit get the accessors from
// the first file only.
#ifndef Q9M_CELL_ACCESSORS_PROVIDED
static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ClockSet
// Description:  Sets the clock. The fraction of the second starts again at 0, otherwise the
//               set second could come up to 10 ms early.
// Parameter:    Q9_u32 julianDay                 day number
//               Q9_u32 seconds                   seconds since midnight
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_ClockSet(Q9_u32 julianDay, Q9_u32 seconds)
{
    Q9M_SetU32(Q9M_CLOCK_DAY, julianDay);
    Q9M_SetU32(Q9M_CLOCK_SEC, seconds);
    Q9M_SetU32(Q9M_CLOCK_TICK, 0UL);
    Q9M_SetU32(Q9M_CLOCK_VALID, 1UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ClockRead
// Description:  Current clock state. The very first read takes the hardware clock.
// Parameter:    Q9_u32 *outDay                   receives the day number
//               Q9_u32 *outSeconds               receives the seconds since midnight
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_ClockRead(Q9_u32 *outDay, Q9_u32 *outSeconds)
{
    if (Q9M_GetU32(Q9M_CLOCK_VALID) == 0UL) {
        Q9_u32 day = 0UL, sec = 0UL;
        Q9M_RtcRead(&day, &sec);
        Q9M_ClockSet(day, sec);
    }
    *outDay = Q9M_GetU32(Q9M_CLOCK_DAY);
    *outSeconds = Q9M_GetU32(Q9M_CLOCK_SEC);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ClockTick
// Description:  Called once per timer interrupt, beside Q9M_AlarmTick. Does nothing before the
//               clock has a state: counting from 0 would fake a wrong time after a cold start.
// Parameter:    none
// Return:       Q9_u32                           1 if a second was completed, else 0
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ClockTick(void)
{
    Q9_u32 ticks;

    if (Q9M_GetU32(Q9M_CLOCK_VALID) == 0UL) {
        return 0UL;
    }

    ticks = Q9M_GetU32(Q9M_CLOCK_TICK) + 1UL;
    if (ticks < Q9M_TICKS_PER_SEC) {
        Q9M_SetU32(Q9M_CLOCK_TICK, ticks);
        return 0UL;
    }

    Q9M_SetU32(Q9M_CLOCK_TICK, 0UL);
    {
        Q9_u32 sec = Q9M_GetU32(Q9M_CLOCK_SEC) + 1UL;
        if (sec >= Q9M_SECS_PER_DAY) {
            sec = 0UL;
            Q9M_SetU32(Q9M_CLOCK_DAY, Q9M_GetU32(Q9M_CLOCK_DAY) + 1UL);
        }
        Q9M_SetU32(Q9M_CLOCK_SEC, sec);
    }
    return 1UL;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysTimeImpl
// Description:  Bridge for Q$Time: state of the system clock (not of the hardware).
//               Format in D0.w: 0 = gregorian (D0.l = 00hhmmss, D1.l = yyyymmdd),
//               1 = julian (D0.l = seconds since midnight, D1.l = day number),
//               2/3 = as 0/1 plus D3.l = (tick rate << 16) | tick.
//               All formats return D2.w = weekday (0 = Sunday); a format above 3 gives $E1.
// Parameter:    none (scratch cells)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysTimeImpl(void)
{
    Q9_u32 format = Q9M_GetU32(Q9M_TIME_SCRATCH_FORMAT) & 0xFFFFUL;
    Q9_u32 day = 0UL, sec = 0UL;
    Q9_u32 tick = 0UL;
    Q9_u32 wday = 0UL;

    if (format > 3UL) {
        Q9M_SetU32(Q9M_TIME_SCRATCH_ERROR, Q9M_ERR_PARAM);
        Q9M_SetU32(Q9M_TIME_SCRATCH_SUCCESS, 0UL);
        return;
    }

    Q9M_ClockRead(&day, &sec);
    tick = Q9M_GetU32(Q9M_CLOCK_TICK);

    wday = (day + 2UL) % 7UL;   // 0 = Sunday .. 6 = Saturday
    Q9M_SetU32(Q9M_TIME_SCRATCH_WDAY, wday);

    if ((format & 1UL) == 0UL) {
        Q9_u32 year = 0UL, month = 0UL, dayOfMonth = 0UL;   // gregorian
        Q9M_DateFromJulian(day, &year, &month, &dayOfMonth);

        Q9M_SetU32(Q9M_STIME_SCRATCH_DATE,
                   (year << 16) | (month << 8) | dayOfMonth);
        Q9M_SetU32(Q9M_STIME_SCRATCH_TIME,
                   ((sec / 3600UL) << 16) | (((sec / 60UL) % 60UL) << 8)
                   | (sec % 60UL));
    } else {
        Q9M_SetU32(Q9M_STIME_SCRATCH_TIME, sec);            // julian
        Q9M_SetU32(Q9M_STIME_SCRATCH_DATE, day);
    }

    if ((format & 2UL) != 0UL) {
        Q9M_SetU32(Q9M_TIME_SCRATCH_TICKS,
                   (Q9M_TICKS_PER_SEC << 16) | (tick & 0xFFFFUL));
    }

    Q9M_SetU32(Q9M_TIME_SCRATCH_SUCCESS, 1UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSTimeImpl
// Description:  Bridge for Q$STime. Values that give no point in time at all (month 13, hour
//               25) are rejected, because such a clock would break every absolute alarm. The
//               length of a month is not checked: 31 September becomes 1 October through the
//               day number formula (pinned down in tests/test_q9m68k_clock.c).
// Parameter:    none (scratch cells)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSTimeImpl(void)
{
    Q9_u32 date = Q9M_GetU32(Q9M_STIME_SCRATCH_DATE);
    Q9_u32 time = Q9M_GetU32(Q9M_STIME_SCRATCH_TIME);
    Q9_u32 year  = (date >> 16) & 0xFFFFUL;
    Q9_u32 month = (date >> 8) & 0xFFUL;
    Q9_u32 day   = date & 0xFFUL;
    Q9_u32 hour  = (time >> 16) & 0xFFUL;
    Q9_u32 min   = (time >> 8) & 0xFFUL;
    Q9_u32 sec   = time & 0xFFUL;
    Q9_u32 jd;

    Q9M_SetU32(Q9M_STIME_SCRATCH_SUCCESS, 0UL);

    if (month == 0UL) {
        // Battery-backed cold start: all from the hardware, the caller may add the century.
        Q9_u32 rYear = 0UL, rMonth = 0UL, rDay = 0UL;
        Q9_u32 rHour = 0UL, rMin = 0UL, rSec = 0UL;
        Q9M_RtcReadFields(&rYear, &rMonth, &rDay, &rHour, &rMin, &rSec);
        if (year != 0UL) {
            rYear = (year / 100UL) * 100UL + (rYear % 100UL);
        }
        year = rYear; month = rMonth; day = rDay;
        hour = rHour; min = rMin; sec = rSec;
    }

    if (hour > 23UL || min > 59UL || sec > 59UL) {
        Q9M_SetU32(Q9M_STIME_SCRATCH_ERROR, Q9M_E_BPADDR);
        return;
    }
    jd = Q9M_JulianFromDate(year, month, day);
    if (jd == 0UL) {
        Q9M_SetU32(Q9M_STIME_SCRATCH_ERROR, Q9M_E_BPADDR);
        return;
    }

    Q9M_ClockSet(jd, hour * 3600UL + min * 60UL + sec);
    Q9M_SetU32(Q9M_STIME_SCRATCH_SUCCESS, 1UL);
}
