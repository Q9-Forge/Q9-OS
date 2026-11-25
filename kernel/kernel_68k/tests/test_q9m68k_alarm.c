//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_alarm.c
//
// Description:  Host test of q9m68k_alarm.c (Q$Alarm). Table and scratch cells are redirected
//               before the include; Q9M_ProcSend and Q9M_ProcIdForDesc are controllable stubs
//               (tested in their own suites). Checked: the alarm bookkeeping and delivery at the
//               right tick.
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

static unsigned char g_fakeGlobals[0x200];
static unsigned char g_alarmTable[0x200];

#define Q9_D_PROC                 ((unsigned long)(g_fakeGlobals + 0x000))
#define Q9M_ALARM_BASE            ((unsigned long)(g_alarmTable + 0x000))
// 28 bytes per entry with 4-byte fields on the target; widened here (Q9_u32 has 8 bytes).
#define Q9M_ALARM_STRIDE          56UL
#define Q9M_ALARM_OFF_PID          8UL
#define Q9M_ALARM_OFF_SIGNAL      16UL
#define Q9M_ALARM_OFF_TICKS       24UL
#define Q9M_ALARM_OFF_DAY         32UL
#define Q9M_ALARM_OFF_SEC         40UL
#define Q9M_ALARM_OFF_CYCLE       48UL
#define Q9M_ALARM_NEXTID          ((unsigned long)(g_alarmTable + 0x100))
#define Q9M_ALARM_SCRATCH_FUNC    ((unsigned long)(g_fakeGlobals + 0x020))
#define Q9M_ALARM_SCRATCH_IDIN    ((unsigned long)(g_fakeGlobals + 0x040))
#define Q9M_ALARM_SCRATCH_SIGNAL  ((unsigned long)(g_fakeGlobals + 0x060))
#define Q9M_ALARM_SCRATCH_TICKS   ((unsigned long)(g_fakeGlobals + 0x080))
#define Q9M_ALARM_SCRATCH_ERROR   ((unsigned long)(g_fakeGlobals + 0x0A0))
#define Q9M_ALARM_SCRATCH_SUCCESS ((unsigned long)(g_fakeGlobals + 0x0C0))
#define Q9M_ALARM_SCRATCH_DATE    ((unsigned long)(g_fakeGlobals + 0x0E0))
// Console signal (SS_SSig): cells and DUART status redirected to test buffers.
static unsigned char g_fakeSra;
#define Q9M_CONSSIG_PID           ((unsigned long)(g_fakeGlobals + 0x100))
#define Q9M_CONSSIG_SIGNAL        ((unsigned long)(g_fakeGlobals + 0x120))
#define Q9M_CONSSIG_SRA           ((unsigned long)&g_fakeSra)

// Controllable stubs (Q9M_ProcSend and Q9M_ProcIdForDesc have their own test suites).
static int g_sendCalls;
static unsigned short g_sendLastPid;
static unsigned short g_sendLastSignal;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcSend
// Description:  Stub: records the delivered signal.
// Parameter:    unsigned short pid
//               unsigned short signal
//               unsigned short *outError
// Return:       int
//-------------------------------------------------------------------------------------------------
int Q9M_ProcSend(unsigned short pid, unsigned short signal, unsigned short *outError)
{
    g_sendCalls++;
    g_sendLastPid = pid;
    g_sendLastSignal = signal;
    *outError = 0;
    return 1;
}

static unsigned short g_idForDesc = 2;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcIdForDesc
// Description:  Stub: returns the preset process id.
// Parameter:    unsigned long desc
// Return:       unsigned short
//-------------------------------------------------------------------------------------------------
unsigned short Q9M_ProcIdForDesc(unsigned long desc)
{
    return desc ? g_idForDesc : 0;
}

// Q9M_JulianFromDate lives in q9m68k_date.c (tested there); here a simple monotonic
// replacement: this test checks the alarm logic, not calendar arithmetic.
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_JulianFromDate
// Description:  Stub: monotonic replacement day number.
// Parameter:    unsigned long y
//               unsigned long m
//               unsigned long d
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_JulianFromDate(unsigned long y, unsigned long m, unsigned long d)
{
    if (m < 1 || m > 12 || d < 1 || d > 31) return 0;
    return y * 400UL + m * 31UL + d;
}

// Controllable clock: the test sets "now" (there is no RTC on the host). The field form serves
// Q9M_RtcReadFields of the clock code (tested in test_q9m68k_clock.c).
static unsigned long g_nowDay = 1000, g_nowSec = 0;
unsigned long g_rtcYear = 2026, g_rtcMonth = 9, g_rtcDay = 18;
unsigned long g_rtcHour = 12, g_rtcMin = 0, g_rtcSec = 0;
#define Q9M_TEST_RTC_OVERRIDE 1

#include "q9m68k_alarm.c"

// Absolute alarms read the system clock; here it shows the same controllable "now".
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ClockRead
// Description:  Stub: returns the controllable "now".
// Parameter:    Q9_u32 *outDay
//               Q9_u32 *outSeconds
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_ClockRead(Q9_u32 *outDay, Q9_u32 *outSeconds)
{
    *outDay = g_nowDay;
    *outSeconds = g_nowSec;
}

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
        printf("[OK]   %-64s = %lu\n", label, (unsigned long)got);
    else {
        printf("[FAIL] %-64s = %lu (expected %lu)\n", label,
               (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     reset
// Description:  Clears globals and alarm table, sets a current process.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void reset(void)
{
    memset(g_fakeGlobals, 0, sizeof(g_fakeGlobals));
    memset(g_alarmTable, 0, sizeof(g_alarmTable));
    Q9M_SetU32(Q9_D_PROC, 0x4000);  // any valid descriptor pointer
    g_sendCalls = 0;
    g_idForDesc = 2;
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9_u32 id = 0, id2 = 0;
    Q9_u16 err;

    // Set: a signal after exactly n ticks, not one tick earlier.
    reset();
    err = 0xFFFF;
    check("set accepts an alarm", (Q9_u32)Q9M_AlarmSet(42, 3, 0, &id, &err), 1);
    check("set returns an alarm id other than 0", (Q9_u32)(id != 0), 1);
    check("set reports no error", (Q9_u32)err, 0);

    check("no signal after tick 1", Q9M_AlarmTick(), 0);
    check("no signal after tick 2", Q9M_AlarmTick(), 0);
    check("the alarm fires after tick 3", Q9M_AlarmTick(), 1);
    check("the signal went to the right process", (Q9_u32)g_sendLastPid, 2);
    check("with the right signal code", (Q9_u32)g_sendLastSignal, 42);
    check("a one-shot alarm fires only once", Q9M_AlarmTick(), 0);
    check("and frees its table slot",
          Q9M_GetU32(Q9M_ALARM_ID(0)), 0);

    // Cycle: repeats at the same interval.
    reset();
    Q9M_AlarmSet(7, 2, 2, &id, &err);
    check("cycle: tick 1 quiet", Q9M_AlarmTick(), 0);
    check("cycle: tick 2 fires", Q9M_AlarmTick(), 1);
    check("cycle: tick 3 quiet", Q9M_AlarmTick(), 0);
    check("cycle: tick 4 fires again", Q9M_AlarmTick(), 1);
    check("cycle keeps its slot",
          (Q9_u32)(Q9M_GetU32(Q9M_ALARM_ID(0)) != 0), 1);
    check("delivered twice in total", (Q9_u32)g_sendCalls, 2);

    // The cycle interval is a full 32-bit field and must not be cut to 16 bits.
    reset();
    Q9M_AlarmSet(8, 2, 70000UL, &id, &err);
    check("cycle accepts a 32-bit interval", Q9M_GetU32(Q9M_ALARM_CYCLE(0)), 70000UL);
    check("a long interval fires correctly first", Q9M_AlarmTick(), 0);
    check("a long interval stays after firing", Q9M_AlarmTick(), 1);
    check("a long interval is not cut to 16 bits", Q9M_GetU32(Q9M_ALARM_CYCLE(0)), 70000UL);

    // Bit 31 selects 1/256 seconds, rounded up to ticks (100 per second).
    check("unit: ticks stay ticks", Q9M_AlarmIntervalToTicks(20UL), 20UL);
    check("unit: 256/256 s = 100 ticks", Q9M_AlarmIntervalToTicks(0x80000100UL), 100UL);
    check("unit: 128/256 s = 50 ticks", Q9M_AlarmIntervalToTicks(0x80000080UL), 50UL);
    check("unit: 1/256 s rounds up to 1 tick", Q9M_AlarmIntervalToTicks(0x80000001UL), 1UL);
    check("unit: 3/256 s = 1.17 ticks -> 2", Q9M_AlarmIntervalToTicks(0x80000003UL), 2UL);
    check("unit: 257/256 s = 100 + 1 ticks", Q9M_AlarmIntervalToTicks(0x80000101UL), 101UL);
    check("unit: 0 stays 0 (refused as interval 0)", Q9M_AlarmIntervalToTicks(0x80000000UL), 0UL);
    check("unit: 10 s (2560/256) = 1000 ticks", Q9M_AlarmIntervalToTicks(0x80000A00UL), 1000UL);
    check("unit: large value without overflow (2^31-1: ceil(n*100/256))", Q9M_AlarmIntervalToTicks(0xFFFFFFFFUL), 838860800UL);
    reset();
    err = 0;
    check("set with 1/256 units is accepted", (Q9_u32)Q9M_AlarmSet(5, 0x80000080UL, 0, &id, &err), 1);
    check("set stores ticks, not 1/256", Q9M_GetU32(Q9M_ALARM_TICKS(0)), 50UL);
    reset();
    Q9M_AlarmSet(5, 0x80000080UL, 0x80000080UL, &id, &err);
    check("cycle: interval converted to ticks", Q9M_GetU32(Q9M_ALARM_CYCLE(0)), 50UL);
    reset();
    check("set with 0/256 s is refused", (Q9_u32)Q9M_AlarmSet(5, 0x80000000UL, 0, &id, &err), 0);
    reset();
    Q9M_AlarmSet(5, 100, 0, &id, &err);
    check("reset with 1/256 units", (Q9_u32)Q9M_AlarmReset(id, 6, 0x80000100UL, &err), 1);
    check("reset stores ticks", Q9M_GetU32(Q9M_ALARM_TICKS(0)), 100UL);

    // Delete with an id: exactly this alarm goes.
    reset();
    Q9M_AlarmSet(1, 5, 0, &id, &err);
    Q9M_AlarmSet(2, 5, 0, &id2, &err);
    check("two alarms have different ids", (Q9_u32)(id != id2), 1);
    check("delete accepts an id", (Q9_u32)Q9M_AlarmDelete(id, &err), 1);
    check("the deleted slot is free", Q9M_GetU32(Q9M_ALARM_ID(0)), 0);
    check("the other alarm stays", Q9M_GetU32(Q9M_ALARM_ID(1)), id2);

    // Delete with 0: all own alarms.
    reset();
    Q9M_AlarmSet(1, 5, 0, &id, &err);
    Q9M_AlarmSet(2, 5, 0, &id2, &err);
    Q9M_AlarmDelete(0, &err);
    check("delete(0) clears all own alarms", Q9M_GetU32(Q9M_ALARM_ID(0)), 0);
    check("also the second", Q9M_GetU32(Q9M_ALARM_ID(1)), 0);

    // Foreign alarms stay: a process may delete only its own.
    reset();
    g_idForDesc = 2;
    Q9M_AlarmSet(1, 5, 0, &id, &err);
    g_idForDesc = 3;  // now another process runs
    Q9M_AlarmSet(2, 5, 0, &id2, &err);
    Q9M_AlarmDelete(0, &err);  // deletes only those of process 3
    check("the foreign alarm stays", Q9M_GetU32(Q9M_ALARM_ID(0)), id);
    check("the own one is gone", Q9M_GetU32(Q9M_ALARM_ID(1)), 0);

    // Cleanup at process end/chain works by descriptor, not by the running process.
    reset();
    g_idForDesc = 2;
    Q9M_AlarmSet(3, 5, 5, &id, &err);
    g_idForDesc = 3;
    Q9M_AlarmSet(4, 5, 0, &id2, &err);
    Q9M_AlarmCleanupProcess(1UL);  // stub map: descriptor 1 -> process 3
    check("cleanup removes all alarms of the target process",
          Q9M_GetU32(Q9M_ALARM_ID(1)), 0);
    check("cleanup keeps alarms of other processes",
          Q9M_GetU32(Q9M_ALARM_ID(0)), id);

    // Errors
    reset();
    err = 0;
    check("interval 0 is refused", (Q9_u32)Q9M_AlarmSet(1, 0, 0, &id, &err), 0);
    check("and reports $D2", (Q9_u32)err, Q9M_E_BPADDR);

    Q9M_SetU32(Q9_D_PROC, 0);
    err = 0;
    check("no alarm without a current process",
          (Q9_u32)Q9M_AlarmSet(1, 5, 0, &id, &err), 0);
    check("and reports $E0", (Q9_u32)err, Q9M_E_PRCID);

    // Table full
    reset();
    {
        Q9_u32 k;
        int okAll = 1;
        for (k = 0; k < Q9M_ALARM_SLOTS; ++k)
            if (!Q9M_AlarmSet(1, 10, 0, &id, &err)) okAll = 0;
        check("all table slots can be used", (Q9_u32)okAll, 1);
        err = 0;
        check("the next alarm is refused cleanly",
              (Q9_u32)Q9M_AlarmSet(1, 10, 0, &id, &err), 0);
        check("and reports $D2", (Q9_u32)err, Q9M_E_BPADDR);
    }

    // Bridge: function codes and full cell width.
    reset();
    Q9M_SetU32(Q9M_ALARM_SCRATCH_FUNC, Q9M_A_SET);
    Q9M_SetU32(Q9M_ALARM_SCRATCH_SIGNAL, 9);
    Q9M_SetU32(Q9M_ALARM_SCRATCH_TICKS, 4);
    Q9M_SysAlarmImpl();
    check("bridge set reports success in full cell width",
          Q9M_GetU32(Q9M_ALARM_SCRATCH_SUCCESS), 1);
    check("bridge set stores the id in the cell",
          (Q9_u32)(Q9M_GetU32(Q9M_ALARM_SCRATCH_IDIN) != 0), 1);

    Q9M_SetU32(Q9M_ALARM_SCRATCH_FUNC, Q9M_A_DELETE);
    Q9M_SetU32(Q9M_ALARM_SCRATCH_IDIN, 0);
    Q9M_SysAlarmImpl();
    check("bridge delete reports success",
          Q9M_GetU32(Q9M_ALARM_SCRATCH_SUCCESS), 1);

    // Absolute alarms (at Julian / at date): due when the clock reaches the target, not earlier,
    // and still when the moment was missed.
    reset();
    g_nowDay = 1000; g_nowSec = 100;
    err = 0xFFFF;
    check("at Julian accepts an absolute alarm",
          (Q9_u32)Q9M_AlarmSetAbsolute(55, 1000, 200, &id, &err), 1);
    check("nothing happens before the moment", Q9M_AlarmTick(), 0);
    g_nowSec = 199;
    check("one second before still nothing", Q9M_AlarmTick(), 0);
    g_nowSec = 200;
    check("it fires exactly at the moment", Q9M_AlarmTick(), 1);
    check("with the right signal", (Q9_u32)g_sendLastSignal, 55);
    check("and is cleared afterwards", Q9M_GetU32(Q9M_ALARM_ID(0)), 0);

    // A missed moment does not expire ("greater than or equal").
    reset();
    g_nowDay = 1000; g_nowSec = 0;
    Q9M_AlarmSetAbsolute(56, 1000, 500, &id, &err);
    g_nowSec = 4000;  // far past it
    check("a missed moment still fires", Q9M_AlarmTick(), 1);

    // A later day counts, not just the time of day.
    reset();
    g_nowDay = 1000; g_nowSec = 50000;
    Q9M_AlarmSetAbsolute(57, 1001, 10, &id, &err);
    check("the day before it stays quiet, even late in the day", Q9M_AlarmTick(), 0);
    g_nowDay = 1001; g_nowSec = 10;
    check("on the target day it fires", Q9M_AlarmTick(), 1);

    reset();
    err = 0;
    check("day number 0 is refused",
          (Q9_u32)Q9M_AlarmSetAbsolute(1, 0, 0, &id, &err), 0);
    err = 0;
    check("seconds from the end of the day are refused",
          (Q9_u32)Q9M_AlarmSetAbsolute(1, 1000, 86400, &id, &err), 0);

    // Bridge: at date converts the calendar date itself.
    reset();
    g_nowDay = 0; g_nowSec = 0;
    Q9M_SetU32(Q9M_ALARM_SCRATCH_FUNC, 3);  // at date
    Q9M_SetU32(Q9M_ALARM_SCRATCH_SIGNAL, 12);
    Q9M_SetU32(Q9M_ALARM_SCRATCH_TICKS, (1UL << 16) | (2UL << 8) | 3UL);  /* 01:02:03 */
    Q9M_SetU32(Q9M_ALARM_SCRATCH_DATE, (2026UL << 16) | (9UL << 8) | 18UL);
    Q9M_SysAlarmImpl();
    check("bridge at date accepts a calendar date",
          Q9M_GetU32(Q9M_ALARM_SCRATCH_SUCCESS), 1);
    check("and stores the converted day number",
          Q9M_GetU32(Q9M_ALARM_DAY(0)), Q9M_JulianFromDate(2026, 9, 18));
    check("and the seconds from hh/mm/ss",
          Q9M_GetU32(Q9M_ALARM_SEC(0)), 1UL * 3600UL + 2UL * 60UL + 3UL);

    Q9M_SetU32(Q9M_ALARM_SCRATCH_TICKS, (25UL << 16));  // hour 25
    Q9M_SysAlarmImpl();
    check("bridge at date refuses an impossible time",
          Q9M_GetU32(Q9M_ALARM_SCRATCH_SUCCESS), 0);
    Q9M_SetU32(Q9M_ALARM_SCRATCH_TICKS, (1UL << 16) | (2UL << 8) | 3UL);

    Q9M_SetU32(Q9M_ALARM_SCRATCH_DATE, (2026UL << 16) | (13UL << 8) | 18UL);  // month 13
    Q9M_SysAlarmImpl();
    check("bridge at date refuses an impossible date",
          Q9M_GetU32(Q9M_ALARM_SCRATCH_SUCCESS), 0);

    // Reset restarts an existing alarm with the same id.
    reset();
    Q9M_SetU32(Q9M_ALARM_SCRATCH_FUNC, 1);
    Q9M_SetU32(Q9M_ALARM_SCRATCH_SIGNAL, 21);
    Q9M_SetU32(Q9M_ALARM_SCRATCH_TICKS, 5);
    Q9M_SysAlarmImpl();
    check("bridge creates an alarm for reset",
          Q9M_GetU32(Q9M_ALARM_SCRATCH_SUCCESS), 1);
    id = Q9M_GetU32(Q9M_ALARM_SCRATCH_IDIN);
    Q9M_SetU32(Q9M_ALARM_SCRATCH_FUNC, 5);
    Q9M_SetU32(Q9M_ALARM_SCRATCH_SIGNAL, 22);
    Q9M_SetU32(Q9M_ALARM_SCRATCH_TICKS, 7);
    Q9M_SysAlarmImpl();
    check("bridge accepts reset",
          Q9M_GetU32(Q9M_ALARM_SCRATCH_SUCCESS), 1);
    check("reset keeps the alarm id",
          Q9M_GetU32(Q9M_ALARM_SCRATCH_IDIN), id);
    check("reset sets the new interval",
          Q9M_GetU32(Q9M_ALARM_TICKS(0)), 7);
    check("reset sets the new signal",
          Q9M_GetU32(Q9M_ALARM_SIGNAL(0)) & 0xFFFFUL, 22);

    Q9M_SetU32(Q9M_ALARM_SCRATCH_FUNC, 99);  // unknown
    Q9M_SysAlarmImpl();
    check("bridge refuses an unknown function code",
          Q9M_GetU32(Q9M_ALARM_SCRATCH_SUCCESS), 0);

    // Console signal (SS_SSig): no signal without registration; with it only at RXRDY, once.
    reset();
    g_sendCalls = 0;
    g_fakeSra = 0x01;
    Q9M_SetU32(Q9M_CONSSIG_PID, 0);
    check("SS_SSig: no signal without registration", Q9M_ConSSigTick(), 0);
    Q9M_SetU32(Q9M_CONSSIG_PID, 7);
    Q9M_SetU32(Q9M_CONSSIG_SIGNAL, 0x55);
    g_fakeSra = 0x0C;  // TXRDY/TXEMT, but no input
    Q9M_AlarmTick();
    check("SS_SSig: no signal without RXRDY", (unsigned long)g_sendCalls, 0);
    g_fakeSra = 0x0D;
    Q9M_AlarmTick();
    check("SS_SSig: RXRDY delivers in the tick", (unsigned long)g_sendCalls, 1);
    check("SS_SSig: receiver", g_sendLastPid, 7);
    check("SS_SSig: signal code", g_sendLastSignal, 0x55);
    check("SS_SSig: registration cleared afterwards", Q9M_GetU32(Q9M_CONSSIG_PID), 0);
    Q9M_AlarmTick();
    check("SS_SSig: delivered only once", (unsigned long)g_sendCalls, 1);

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
