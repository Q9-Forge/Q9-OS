//-------------------------------------------------------------------------------------------------
// File:         q9m68k_alarm.c
//
// Description:  Q$Alarm (callcode $56): relative, cyclic and absolute alarms that send a signal
//               to the process that set them. Also the hardware clock reader (RTC72421) and the
//               console input signal of the kernel's own console.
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
// 26-12-06| 0.11| Delegate interval conversion to kernel_common/q9k_time                   | gud
// 26-12-06| 0.12| Delegate tick countdown and abs due check to kernel_common/q9k_alarm     | gud
//---------+-----+--------------------------------------------------------------------------+------
//
// Q$Alarm, function in D1.w:
//   0 delete   D0.l = alarm id (0 = all alarms of the caller)
//   1 set      D2.w = signal, D3.l = interval              -> D0.l = alarm id
//   2 cycle    as set, the alarm repeats
//   3 at date  D2.w = signal, D3.l = time (00hhmmss), D4.l = date (yyyymmdd)
//   4 at julian D2.w = signal, D3.l = seconds since midnight, D4.l = day number
//   5 reset    D0.l = alarm id, D2.w = new signal, D3.l = new interval (the alarm becomes
//              relative; a cycle interval is kept)
//
// Interval: bit 31 set = the low 31 bits are 1/256 seconds, else ticks (10 ms); every time is
// rounded up to whole ticks. Absolute alarms compare with the system clock (q9m68k_clock.c), so
// a time set with Q$STime counts for alarms as well.
//
// The alarms live in a table of the kernel's own (8 entries), not in the alarm queues of the
// system globals: no module reads alarm nodes.

#include "q9m68k_config.h"
#include "q9k_time.h"
#include "q9k_alarm.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

extern int Q9M_ProcSend(Q9_u16 pid, Q9_u16 signal, Q9_u16 *outError); // q9m68k_procsleep.c
extern Q9_u16 Q9M_ProcIdForDesc(Q9_u32 desc);                         // q9m68k_procapi.c
extern Q9_u32 Q9M_JulianFromDate(Q9_u32 year, Q9_u32 month, Q9_u32 day); // q9m68k_date.c
extern void   Q9M_RtcRead(Q9_u32 *outDay, Q9_u32 *outSeconds);        // below in this file
extern void   Q9M_ClockRead(Q9_u32 *outDay, Q9_u32 *outSeconds);      // q9m68k_clock.c

#ifndef Q9_D_PROC
#define Q9_D_PROC 0x04CUL
#endif

// Alarm table: fixed pool after the Q$DatMod scratch ($19B8..$19D8) and the minimum priority
// cell ($19E0).
#ifndef Q9M_ALARM_BASE
#define Q9M_ALARM_BASE   0x1A00UL
#endif
#define Q9M_ALARM_SLOTS  8UL
// Entry: 28 bytes of 4-byte fields; the cycle is a full long (packing it into the signal word
// once cut valid 32-bit intervals). A 64-bit test host overrides the layout.
#ifndef Q9M_ALARM_STRIDE
#define Q9M_ALARM_STRIDE     28UL
#define Q9M_ALARM_OFF_PID     4UL
#define Q9M_ALARM_OFF_SIGNAL  8UL
#define Q9M_ALARM_OFF_TICKS  12UL
#define Q9M_ALARM_OFF_DAY    16UL   // absolute alarm: day number, 0 = relative
#define Q9M_ALARM_OFF_SEC    20UL   // absolute alarm: seconds since midnight
#define Q9M_ALARM_OFF_CYCLE  24UL   // cyclic alarm: full 32-bit interval
#endif
#define Q9M_ALARM_ID(i)       (Q9M_ALARM_BASE + (i) * Q9M_ALARM_STRIDE)       // Q9_u32: 0 = free
#define Q9M_ALARM_PID(i)      (Q9M_ALARM_ID(i) + Q9M_ALARM_OFF_PID)            // Q9_u32: receiver
#define Q9M_ALARM_SIGNAL(i)   (Q9M_ALARM_ID(i) + Q9M_ALARM_OFF_SIGNAL)         // Q9_u32: signal
#define Q9M_ALARM_TICKS(i)    (Q9M_ALARM_ID(i) + Q9M_ALARM_OFF_TICKS)          // Q9_u32: ticks left
#define Q9M_ALARM_DAY(i)      (Q9M_ALARM_ID(i) + Q9M_ALARM_OFF_DAY)            // Q9_u32: target day
#define Q9M_ALARM_SEC(i)      (Q9M_ALARM_ID(i) + Q9M_ALARM_OFF_SEC)            // Q9_u32: target second
#define Q9M_ALARM_CYCLE(i)    (Q9M_ALARM_ID(i) + Q9M_ALARM_OFF_CYCLE)          // Q9_u32: cycle

// Running counter for alarm ids, right after the table.
#ifndef Q9M_ALARM_NEXTID
#define Q9M_ALARM_NEXTID (Q9M_ALARM_BASE + Q9M_ALARM_SLOTS * Q9M_ALARM_STRIDE)
#endif

#ifndef Q9M_TICKS_PER_SEC
#define Q9M_TICKS_PER_SEC 100UL   // as q9m68k_clock.c / q9m68k_procsleep.c: 10 ms per tick
#endif

#define Q9M_A_DELETE 0U
#define Q9M_A_SET    1U
#define Q9M_A_CYCLE  2U
#define Q9M_A_ATDATE 3U
#define Q9M_A_ATJUL  4U
#define Q9M_A_RESET  5U

#define Q9M_E_UNKSVC 0x00D0U // unknown service request
#define Q9M_E_BPADDR 0x00D2U // bad parameter or address
#define Q9M_E_PRCID  0x00E0U // illegal process id

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AlarmIntervalToTicks
// Description:  Interval to ticks: bit 31 selects 1/256 seconds, rounded up to whole ticks
//               without overflow (whole seconds and rest are converted separately).
// Parameter:    Q9_u32 interval                  interval of the caller
// Return:       Q9_u32                           ticks
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_AlarmIntervalToTicks(Q9_u32 interval)
{
    return (Q9_u32)q9k_time_interval_to_ticks_ceil((uint32_t)interval,
                                                   (uint32_t)Q9M_TICKS_PER_SEC);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AlarmSet
// Description:  Functions set and cycle. An alarm without waiting time is rejected (it would
//               have to fire inside the call).
// Parameter:    Q9_u16 signal                    signal code
//               Q9_u32 ticks                     interval
//               Q9_u32 cycleTicks                repeat interval, 0 = once
//               Q9_u32 *outId                    receives the alarm id
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_AlarmSet(Q9_u16 signal, Q9_u32 ticks, Q9_u32 cycleTicks,
                 Q9_u32 *outId, Q9_u16 *outError)
{
    Q9_u32 desc = Q9M_GetU32(Q9_D_PROC);
    Q9_u16 pid;
    Q9_u32 i;
    Q9_u32 id;

    *outId = 0;
    *outError = 0;

    ticks = Q9M_AlarmIntervalToTicks(ticks);
    cycleTicks = Q9M_AlarmIntervalToTicks(cycleTicks);
    if (ticks == 0UL) {
        *outError = Q9M_E_BPADDR;
        return 0;
    }

    if (desc == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }
    pid = Q9M_ProcIdForDesc(desc);
    if (pid == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }

    for (i = 0; i < Q9M_ALARM_SLOTS; ++i) {
        if (Q9M_GetU32(Q9M_ALARM_ID(i)) == 0UL)
            break;
    }
    if (i >= Q9M_ALARM_SLOTS) {
        *outError = Q9M_E_BPADDR;   // table full
        return 0;
    }

    id = Q9M_GetU32(Q9M_ALARM_NEXTID) + 1UL;
    if (id == 0UL)
        id = 1UL;                    // 0 means "all"
    Q9M_SetU32(Q9M_ALARM_NEXTID, id);

    Q9M_SetU32(Q9M_ALARM_ID(i), id);
    Q9M_SetU32(Q9M_ALARM_PID(i), (Q9_u32)pid);
    Q9M_SetU32(Q9M_ALARM_SIGNAL(i), (Q9_u32)signal);
    Q9M_SetU32(Q9M_ALARM_TICKS(i), ticks);
    Q9M_SetU32(Q9M_ALARM_CYCLE(i), cycleTicks);

    *outId = id;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AlarmReset
// Description:  Function reset: the alarm keeps its id; signal and relative time are replaced.
//               An absolute alarm becomes relative; a cycle interval stays.
// Parameter:    Q9_u32 id                        alarm id of the caller
//               Q9_u16 signal                    new signal
//               Q9_u32 ticks                     new interval
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_AlarmReset(Q9_u32 id, Q9_u16 signal, Q9_u32 ticks,
                   Q9_u16 *outError)
{
    Q9_u32 desc = Q9M_GetU32(Q9_D_PROC);
    Q9_u16 pid;
    Q9_u32 i;

    *outError = 0;
    ticks = Q9M_AlarmIntervalToTicks(ticks);
    if (ticks == 0UL) {
        *outError = Q9M_E_BPADDR;
        return 0;
    }
    if (desc == 0UL) {
        *outError = Q9M_E_PRCID;
        return 0;
    }
    pid = Q9M_ProcIdForDesc(desc);
    if (pid == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }
    for (i = 0; i < Q9M_ALARM_SLOTS; ++i) {
        Q9_u32 slotId = Q9M_GetU32(Q9M_ALARM_ID(i));
        if (slotId != id || Q9M_GetU32(Q9M_ALARM_PID(i)) != (Q9_u32)pid)
            continue;
        Q9M_SetU32(Q9M_ALARM_SIGNAL(i), (Q9_u32)signal);
        Q9M_SetU32(Q9M_ALARM_TICKS(i), ticks);
        Q9M_SetU32(Q9M_ALARM_DAY(i), 0UL);
        Q9M_SetU32(Q9M_ALARM_SEC(i), 0UL);
        return 1;
    }
    *outError = Q9M_E_BPADDR;
    return 0;
}


// RTC72421 of the Q9 board at $FFFFD000 (the same source as Q9M_SysFTime): +0 seconds,
// +2 minutes, +4 hours, +6 day, +8 month, +10 year (two digits, +2000); one BCD digit per nibble.
#ifndef Q9M_RTC_BASE
#define Q9M_RTC_BASE 0xFFFFD000UL
#endif

#ifndef Q9M_TEST_RTC_OVERRIDE
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_RtcBcd
// Description:  Reads one BCD register of the hardware clock and returns its binary value.
// Parameter:    Q9_u32 offset                    register offset from the clock base
// Return:       Q9_u32                           binary value
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_RtcBcd(Q9_u32 offset)
{
    Q9_u32 raw = (Q9_u32)(*(volatile Q9_u8 *)(Q9M_RTC_BASE + offset));
    return ((raw >> 4) & 0x0FUL) * 10UL + (raw & 0x0FUL);
}
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_RtcReadFields
// Description:  Hardware clock as separate fields (Q$STime needs them; Q9M_RtcRead converts
//               them, so both read the registers in one place). A host test supplies the values.
// Parameter:    Q9_u32 *outYear .. *outSec       receive year, month, day, hour, minute, second
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_RtcReadFields(Q9_u32 *outYear, Q9_u32 *outMonth, Q9_u32 *outDay,
                       Q9_u32 *outHour, Q9_u32 *outMin, Q9_u32 *outSec)
{
#ifdef Q9M_TEST_RTC_OVERRIDE
    extern unsigned long g_rtcYear, g_rtcMonth, g_rtcDay;
    extern unsigned long g_rtcHour, g_rtcMin, g_rtcSec;
    *outYear = g_rtcYear; *outMonth = g_rtcMonth; *outDay = g_rtcDay;
    *outHour = g_rtcHour; *outMin = g_rtcMin; *outSec = g_rtcSec;
#else
    *outSec   = Q9M_RtcBcd(0);
    *outMin   = Q9M_RtcBcd(2);
    *outHour  = Q9M_RtcBcd(4);
    *outDay   = Q9M_RtcBcd(6);
    *outMonth = Q9M_RtcBcd(8);
    *outYear  = Q9M_RtcBcd(10) + 2000UL;
#endif
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_RtcRead
// Description:  Hardware clock as day number and seconds since midnight, the same pair an
//               absolute alarm stores.
// Parameter:    Q9_u32 *outDay                   receives the day number
//               Q9_u32 *outSeconds               receives the seconds since midnight
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_RtcRead(Q9_u32 *outDay, Q9_u32 *outSeconds)
{
#ifdef Q9M_TEST_RTC_OVERRIDE
    extern unsigned long g_nowDay, g_nowSec;
    *outDay = g_nowDay;
    *outSeconds = g_nowSec;
    return;
#else
    Q9_u32 year, month, day, hour, min, sec;
    Q9M_RtcReadFields(&year, &month, &day, &hour, &min, &sec);
    *outSeconds = hour * 3600UL + min * 60UL + sec;
    *outDay = Q9M_JulianFromDate(year, month, day);
#endif
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AlarmSetAbsolute
// Description:  Functions at date and at julian, after the date has been converted to a day
//               number.
// Parameter:    Q9_u16 signal                    signal code
//               Q9_u32 julianDay                 target day
//               Q9_u32 seconds                   target second of the day
//               Q9_u32 *outId                    receives the alarm id
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_AlarmSetAbsolute(Q9_u16 signal, Q9_u32 julianDay, Q9_u32 seconds,
                         Q9_u32 *outId, Q9_u16 *outError)
{
    Q9_u32 desc = Q9M_GetU32(Q9_D_PROC);
    Q9_u16 pid;
    Q9_u32 i;
    Q9_u32 id;

    *outId = 0;
    *outError = 0;

    if (julianDay == 0UL || seconds >= 24UL * 3600UL) {
        *outError = Q9M_E_BPADDR;
        return 0;
    }
    if (desc == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }
    pid = Q9M_ProcIdForDesc(desc);
    if (pid == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }

    for (i = 0; i < Q9M_ALARM_SLOTS; ++i) {
        if (Q9M_GetU32(Q9M_ALARM_ID(i)) == 0UL)
            break;
    }
    if (i >= Q9M_ALARM_SLOTS) {
        *outError = Q9M_E_BPADDR;
        return 0;
    }

    id = Q9M_GetU32(Q9M_ALARM_NEXTID) + 1UL;
    if (id == 0UL)
        id = 1UL;
    Q9M_SetU32(Q9M_ALARM_NEXTID, id);

    Q9M_SetU32(Q9M_ALARM_ID(i), id);
    Q9M_SetU32(Q9M_ALARM_PID(i), (Q9_u32)pid);
    Q9M_SetU32(Q9M_ALARM_SIGNAL(i), (Q9_u32)signal);
    Q9M_SetU32(Q9M_ALARM_TICKS(i), 0UL);      // 0 = no tick counter: absolute
    Q9M_SetU32(Q9M_ALARM_DAY(i), julianDay);
    Q9M_SetU32(Q9M_ALARM_SEC(i), seconds);
    Q9M_SetU32(Q9M_ALARM_CYCLE(i), 0UL);

    *outId = id;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AlarmDelete
// Description:  Function delete. id 0 deletes all alarms of the caller; alarms of other
//               processes are never touched. Nothing to delete is no error.
// Parameter:    Q9_u32 id                        alarm id, 0 = all of the caller
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 without a current process
//-------------------------------------------------------------------------------------------------
int Q9M_AlarmDelete(Q9_u32 id, Q9_u16 *outError)
{
    Q9_u32 desc = Q9M_GetU32(Q9_D_PROC);
    Q9_u16 pid;
    Q9_u32 i;

    *outError = 0;

    if (desc == 0) {
        *outError = Q9M_E_PRCID;
        return 0;
    }
    pid = Q9M_ProcIdForDesc(desc);

    for (i = 0; i < Q9M_ALARM_SLOTS; ++i) {
        Q9_u32 slotId = Q9M_GetU32(Q9M_ALARM_ID(i));

        if (slotId == 0UL)
            continue;
        if (Q9M_GetU32(Q9M_ALARM_PID(i)) != (Q9_u32)pid)
            continue;               // alarm of another process
        if (id != 0UL && slotId != id)
            continue;

        Q9M_SetU32(Q9M_ALARM_ID(i), 0UL);
        Q9M_SetU32(Q9M_ALARM_PID(i), 0UL);
        Q9M_SetU32(Q9M_ALARM_SIGNAL(i), 0UL);
        Q9M_SetU32(Q9M_ALARM_TICKS(i), 0UL);
        Q9M_SetU32(Q9M_ALARM_DAY(i), 0UL);
        Q9M_SetU32(Q9M_ALARM_SEC(i), 0UL);
        Q9M_SetU32(Q9M_ALARM_CYCLE(i), 0UL);
    }
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AlarmCleanupProcess
// Description:  Removes all alarms of a process when it ends or chains (an alarm must not
//               outlive its process). Works on a given descriptor, not the current process, so
//               collecting a zombie cleans the dead child.
// Parameter:    Q9_u32 desc                      process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_AlarmCleanupProcess(Q9_u32 desc)
{
    Q9_u16 pid;
    Q9_u32 i;

    if (desc == 0UL)
        return;
    pid = Q9M_ProcIdForDesc(desc);
    if (pid == 0U)
        return;

    for (i = 0; i < Q9M_ALARM_SLOTS; ++i) {
        if (Q9M_GetU32(Q9M_ALARM_ID(i)) == 0UL ||
            Q9M_GetU32(Q9M_ALARM_PID(i)) != (Q9_u32)pid)
            continue;
        Q9M_SetU32(Q9M_ALARM_ID(i), 0UL);
        Q9M_SetU32(Q9M_ALARM_PID(i), 0UL);
        Q9M_SetU32(Q9M_ALARM_SIGNAL(i), 0UL);
        Q9M_SetU32(Q9M_ALARM_TICKS(i), 0UL);
        Q9M_SetU32(Q9M_ALARM_DAY(i), 0UL);
        Q9M_SetU32(Q9M_ALARM_SEC(i), 0UL);
        Q9M_SetU32(Q9M_ALARM_CYCLE(i), 0UL);
    }
}

// Input signal of the kernel console: Q$SetStt with "send signal on data ready" ($1A) asks for
// a signal when input arrives, "release" ($1B) cancels it. The console has no receive
// interrupt, so Q9M_SysFISetStt (q9m68k_entry.a) stores receiver and signal in two cells and
// the tick tests the DUART receive bit. The request is used up by the signal; a key is reported
// at most one tick late. The addresses can be overridden by a host test.
#ifndef Q9M_CONSSIG_PID
#define Q9M_CONSSIG_PID     0x1F14UL   // Q9_u32: 0 = no request
#endif
#ifndef Q9M_CONSSIG_SIGNAL
#define Q9M_CONSSIG_SIGNAL  0x1F18UL   // Q9_u32: signal code
#endif
#ifndef Q9M_CONSSIG_SRA
#define Q9M_CONSSIG_SRA     0xFFFFF002UL // DUART status A, bit 0 = receiver ready
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ConSSigTick
// Description:  Sends the requested console signal when input is ready (once per tick).
// Parameter:    none
// Return:       Q9_u32                           1 if a signal was sent, else 0
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ConSSigTick(void)
{
    Q9_u32 pid = Q9M_GetU32(Q9M_CONSSIG_PID);
    Q9_u16 err = 0;

    if (pid == 0UL)
        return 0;
    if ((*(volatile Q9_u8 *)Q9M_CONSSIG_SRA & 0x01U) == 0U)
        return 0;
    Q9M_SetU32(Q9M_CONSSIG_PID, 0UL);
    Q9M_ProcSend((Q9_u16)pid, (Q9_u16)Q9M_GetU32(Q9M_CONSSIG_SIGNAL), &err);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AlarmTick
// Description:  Once per tick from the scheduler. Counts every relative alarm down and sends its
//               signal at the end; a cyclic alarm is reloaded, a single one freed. An absolute
//               alarm fires as soon as the system time has reached or passed its target, so a
//               missed moment is not lost; the clock is read at most once per tick and only if
//               there is an absolute alarm. Signals go through Q$Send, so the signal mask
//               applies (a masked signal stays pending).
// Parameter:    none
// Return:       Q9_u32                           number of alarms fired (for the host test)
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_AlarmTick(void)
{
    Q9_u32 fired = 0;
    Q9_u32 i;
    Q9_u32 nowDay = 0, nowSec = 0;
    int haveNow = 0;

    Q9M_ConSSigTick();   // not counted in "fired"

    for (i = 0; i < Q9M_ALARM_SLOTS; ++i) {
        Q9_u32 ticks;

        if (Q9M_GetU32(Q9M_ALARM_ID(i)) == 0UL)
            continue;

        ticks = Q9M_GetU32(Q9M_ALARM_TICKS(i));

        if (ticks == 0UL) {
            Q9_u32 day = Q9M_GetU32(Q9M_ALARM_DAY(i));   // absolute alarm

            if (!haveNow) {
                Q9M_ClockRead(&nowDay, &nowSec);
                haveNow = 1;
            }
            if (!q9k_alarm_abs_due((uint32_t)day, (uint32_t)Q9M_GetU32(Q9M_ALARM_SEC(i)),
                                   (uint32_t)nowDay, (uint32_t)nowSec))
                continue;
            {
                Q9_u32 packed = Q9M_GetU32(Q9M_ALARM_SIGNAL(i));
                Q9_u16 signal = (Q9_u16)(packed & 0xFFFFUL);
                Q9_u16 err = 0;

                Q9M_ProcSend((Q9_u16)Q9M_GetU32(Q9M_ALARM_PID(i)), signal, &err);
                fired++;
                Q9M_SetU32(Q9M_ALARM_ID(i), 0UL);
                Q9M_SetU32(Q9M_ALARM_PID(i), 0UL);
                Q9M_SetU32(Q9M_ALARM_SIGNAL(i), 0UL);
                Q9M_SetU32(Q9M_ALARM_TICKS(i), 0UL);
                Q9M_SetU32(Q9M_ALARM_DAY(i), 0UL);
                Q9M_SetU32(Q9M_ALARM_SEC(i), 0UL);
                Q9M_SetU32(Q9M_ALARM_CYCLE(i), 0UL);
            }
            continue;
        }

        {
            uint32_t rem = (uint32_t)ticks;
            uint32_t cycle = (uint32_t)Q9M_GetU32(Q9M_ALARM_CYCLE(i));
            int active = 0;

            if (!q9k_alarm_tick_step(&rem, cycle, &active)) {
                Q9M_SetU32(Q9M_ALARM_TICKS(i), (Q9_u32)rem);
                continue;
            }
            {
                Q9_u32 packed = Q9M_GetU32(Q9M_ALARM_SIGNAL(i));
                Q9_u16 signal = (Q9_u16)(packed & 0xFFFFUL);
                Q9_u16 err = 0;

                Q9M_ProcSend((Q9_u16)Q9M_GetU32(Q9M_ALARM_PID(i)), signal, &err);
                fired++;
                if (active) {
                    Q9M_SetU32(Q9M_ALARM_TICKS(i), (Q9_u32)rem);
                } else {
                    Q9M_SetU32(Q9M_ALARM_ID(i), 0UL);
                    Q9M_SetU32(Q9M_ALARM_PID(i), 0UL);
                    Q9M_SetU32(Q9M_ALARM_SIGNAL(i), 0UL);
                    Q9M_SetU32(Q9M_ALARM_TICKS(i), 0UL);
                    Q9M_SetU32(Q9M_ALARM_DAY(i), 0UL);
                    Q9M_SetU32(Q9M_ALARM_SEC(i), 0UL);
                    Q9M_SetU32(Q9M_ALARM_CYCLE(i), 0UL);
                }
            }
        }
    }
    return fired;
}

// Scratch cells for Q$Alarm at $1B00, with room after the alarm table. The table once grew into
// an earlier scratch block that followed it directly, and the seventh alarm would have
// overwritten the call's arguments; the host test cannot see such overlaps. The check below
// turns a new overlap into a build error.
#ifndef Q9M_ALARM_SCRATCH_FUNC
#define Q9M_ALARM_SCRATCH_FUNC   0x1B00UL // Q9_u32: D1.w in = function
#define Q9M_ALARM_SCRATCH_IDIN   0x1B04UL // Q9_u32: D0.l in / D0.l out = id
#define Q9M_ALARM_SCRATCH_SIGNAL 0x1B08UL // Q9_u32: D2.w in
#define Q9M_ALARM_SCRATCH_TICKS  0x1B0CUL // Q9_u32: D3.l in = interval / time
#define Q9M_ALARM_SCRATCH_ERROR  0x1B10UL // Q9_u32: D1.w out on error
#define Q9M_ALARM_SCRATCH_SUCCESS 0x1B14UL // Q9_u32: 0/1
#define Q9M_ALARM_SCRATCH_DATE   0x1B18UL // Q9_u32: D4.l in = date / day number
#define Q9M_ALARM_ADDRESSES_ARE_REAL 1
#endif

// Only in the kernel build; in the host test both addresses are pointer expressions.
#ifdef Q9M_ALARM_ADDRESSES_ARE_REAL
typedef char Q9M_AlarmTableMustNotReachScratch[
    (Q9M_ALARM_NEXTID + 4UL <= Q9M_ALARM_SCRATCH_FUNC) ? 1 : -1];
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysAlarmImpl
// Description:  Bridge for Q$Alarm: selects the function. "At date" takes date and time in the
//               field encoding (one byte each for hour, minute, second); "at julian" takes the
//               seconds since midnight directly.
// Parameter:    none (scratch cells)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysAlarmImpl(void)
{
    Q9_u32 func = Q9M_GetU32(Q9M_ALARM_SCRATCH_FUNC) & 0xFFFFUL;
    Q9_u32 id = 0;
    Q9_u16 err = 0;
    int ok;

    switch (func) {
    case Q9M_A_DELETE:
        ok = Q9M_AlarmDelete(Q9M_GetU32(Q9M_ALARM_SCRATCH_IDIN), &err);
        break;
    case Q9M_A_SET:
        ok = Q9M_AlarmSet((Q9_u16)Q9M_GetU32(Q9M_ALARM_SCRATCH_SIGNAL),
                          Q9M_GetU32(Q9M_ALARM_SCRATCH_TICKS), 0UL, &id, &err);
        break;
    case Q9M_A_CYCLE:
        {
            Q9_u32 iv = Q9M_GetU32(Q9M_ALARM_SCRATCH_TICKS);
            ok = Q9M_AlarmSet((Q9_u16)Q9M_GetU32(Q9M_ALARM_SCRATCH_SIGNAL),
                              iv, iv, &id, &err);
        }
        break;
    case Q9M_A_ATJUL:
        ok = Q9M_AlarmSetAbsolute((Q9_u16)Q9M_GetU32(Q9M_ALARM_SCRATCH_SIGNAL),
                                  Q9M_GetU32(Q9M_ALARM_SCRATCH_DATE),
                                  Q9M_GetU32(Q9M_ALARM_SCRATCH_TICKS),
                                  &id, &err);
        break;
    case Q9M_A_ATDATE:
        {
            Q9_u32 packed = Q9M_GetU32(Q9M_ALARM_SCRATCH_DATE);
            Q9_u32 clock  = Q9M_GetU32(Q9M_ALARM_SCRATCH_TICKS);
            Q9_u32 jd = Q9M_JulianFromDate((packed >> 16) & 0xFFFFUL,
                                           (packed >> 8) & 0xFFUL,
                                           packed & 0xFFUL);
            Q9_u32 hh = (clock >> 16) & 0xFFUL;
            Q9_u32 mm = (clock >> 8) & 0xFFUL;
            Q9_u32 ss = clock & 0xFFUL;
            if (jd == 0UL || hh > 23UL || mm > 59UL || ss > 59UL) {
                ok = 0;
                err = Q9M_E_BPADDR;
            } else {
                ok = Q9M_AlarmSetAbsolute((Q9_u16)Q9M_GetU32(Q9M_ALARM_SCRATCH_SIGNAL),
                                          jd, hh * 3600UL + mm * 60UL + ss,
                                          &id, &err);
            }
        }
        break;
    case Q9M_A_RESET:
        id = Q9M_GetU32(Q9M_ALARM_SCRATCH_IDIN);
        ok = Q9M_AlarmReset(id,
                            (Q9_u16)Q9M_GetU32(Q9M_ALARM_SCRATCH_SIGNAL),
                            Q9M_GetU32(Q9M_ALARM_SCRATCH_TICKS), &err);
        break;
    default:
        ok = 0;
        err = Q9M_E_UNKSVC;
        break;
    }

    if (ok) {
        Q9M_SetU32(Q9M_ALARM_SCRATCH_IDIN, id);
        Q9M_SetU32(Q9M_ALARM_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_ALARM_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_ALARM_SCRATCH_SUCCESS, 0UL);
    }
}
