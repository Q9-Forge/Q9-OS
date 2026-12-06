//-------------------------------------------------------------------------------------------------
// File:         q9m68k_sched.c
//
// Description:  Preemptive scheduler: active (ready) queue with priority and age, wait queue,
//               sleep queue, the tick work and the choice of the next process.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-26| 0.11| No switch while the process is inside a manager service (P$Preempt)     | cla
// 26-12-06| 0.12| Delegate aging calculation to kernel_common/q9k_sched                    | gud
//---------+-----+--------------------------------------------------------------------------+------
//
// Rules:
// - Every process has a fixed priority and a changing age, the sort key of the active queue.
// - A process entering the active queue gets age = priority; all others in the queue age by
//   one (no low-priority process starves). Ages stop at $FFFF.
// - When the time slice of the running process is over, the process with the highest age runs.
// - Tick = 10 ms (board timer), time slice = Q9M_SCHED_TSLICE ticks (2).
// - Q$AProc can hand the CPU to a process of higher priority at once (Q9M_SchedCommitPreempt);
//   preemption on wake-up from sleep, wait or signals is not done yet.
// - System state is not preempted: while the running process is inside a service
//   of the I/O manager or a file manager (pre-emption counter at $3AC > 0, raised by the trap
//   path around every external service and by the file managers around driver calls), the
//   switch waits; the slice stays 0, so the first tick after the service switches. The
//   managers, file managers and drivers rely on this instead of locks (Q9M_SchedHoldSwitch).
//
// Saving and restoring the registers at a tick is done in assembler (Q9M_TimerIRQHandler,
// q9m68k_entry.a); this file only touches the current process cell and the queues. There is no
// SMP: the queues are protected by interrupt masking only. A multi-core target would need a real
// spinlock here.

#include "q9m68k_config.h"
#include "q9k_sched.h"

extern unsigned long Q9M_AlarmTick(void);   // q9m68k_alarm.c
extern unsigned long Q9M_ClockTick(void);   // q9m68k_clock.c

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

#ifndef Q9_D_PROC
#define Q9_D_PROC 0x04CUL   // see q9m68k_sysglob.h
#endif

// Queue heads (sentinels) are kernel cells of their own, not the queue fields of the system
// globals: a sentinel is treated like a descriptor with its links at +$30/+$34, and next to
// the system-global queue fields those offsets hit other system globals (e.g. +$34 of the active
// queue field is the second compatibility byte). Each sentinel needs $38 bytes.
#ifndef Q9M_READYQ_SENTINEL_ADDR
#define Q9M_READYQ_SENTINEL_ADDR 0x1240UL   // after Q9M_SCHED_SLICE_ADDR ($123C, 2 bytes)
#endif

// Wait queue for processes blocked in Q$Wait (after the fork scratch cells, q9m68k_firstproc.c).
#ifndef Q9M_WAITQ_SENTINEL_ADDR
#define Q9M_WAITQ_SENTINEL_ADDR 0x12A0UL
#endif

// Sleep queue for processes in Q$Sleep (after the wait/exit cells $12D8..$12F0,
// q9m68k_procend.c).
#ifndef Q9M_SLEEPQ_SENTINEL_ADDR
#define Q9M_SLEEPQ_SENTINEL_ADDR 0x12F0UL
#endif

// Descriptor fields: priority word at $18, age word at $1A, state word at $1C. The age must not
// spill into the state word: drivers test bit 1 of the state's high byte after waking up and
// take a set bit for a condemned process.
#define Q9M_PROCDESC_STATE_OFF    0x1DUL   // low byte of the state word: state letter (high byte stays 0)
#define Q9M_PROCDESC_PRIORITY_OFF 0x19UL   // low byte of the priority word
#define Q9M_PROCDESC_AGE_OFF      0x1AUL   // age (word)
#ifndef Q9M_PROCDESC_PREEMPT_OFF
#define Q9M_PROCDESC_PREEMPT_OFF  0x3ACUL  // Q9_u32: pre-emption counter (manager services)
#endif
#ifndef Q9M_PROCDESC_SLEEPTICKS_OFF
#define Q9M_PROCDESC_SLEEPTICKS_OFF 0x1C4UL   // see q9m68k_firstproc.c
#endif
#define Q9M_PROCDESC_STATE_ACTIVE 'a'
#define Q9M_PROCDESC_STATE_SLEEPING 's'  // set by q9m68k_procsleep.c
#define Q9M_PROCDESC_STATE_ZOMBIE 'z'    // set by q9m68k_procend.c
#define Q9M_PROCDESC_STATE_IDLE 'i'      // set by Q9M_ProcCreateIdle (q9m68k_firstproc.c)
#define Q9M_SLEEP_INFINITE 0xFFFFFFFFUL  // Sleep(0)
#ifndef Q9M_READYQ_NEXT_OFF
#define Q9M_READYQ_NEXT_OFF 0x30UL
#endif
#ifndef Q9M_READYQ_PREV_OFF
#define Q9M_READYQ_PREV_OFF 0x34UL
#endif

// Set <> 0 by Q9M_TimerIRQHandler when the interrupted code ran with an interrupt mask (an
// interrupt handler of a lower level or a locked section). Then the tick is counted but no
// process switch happens: a switch would leave the interrupted handler half done on the old
// process's stack while its level is free again.
#ifndef Q9M_SCHED_NOSWITCH_ADDR
#define Q9M_SCHED_NOSWITCH_ADDR 0x2488UL   // Q9_u32
#endif

// Ticks left of the current time slice (after Q9M_MODDIR_HEAD_ADDR at $1238).
#ifndef Q9M_SCHED_SLICE_ADDR
#define Q9M_SCHED_SLICE_ADDR 0x123CUL
#endif
#define Q9M_SCHED_TSLICE 2U   // ticks per time slice

#ifndef Q9M_SCHED_MINPTY_ADDR
// Minimum priority: a process below it is not chosen (this is how a process is suspended). It
// is a kernel cell of its own and not the system global at $55E: in this system that address
// holds something else, and reading it as the limit locked out every process at boot. 0 = no
// limit.
#define Q9M_SCHED_MINPTY_ADDR 0x19E0UL
#endif

#ifndef Q9M_SCHED_MAXAGE_ADDR
// Maximum age: when set, processes with a priority at or above it do not age, the others do not
// age beyond it. A kernel cell for the same reason as the minimum priority; 0 = off (default).
// Read and set through Q$SetSys (q9m68k_setsys.c).
#define Q9M_SCHED_MAXAGE_ADDR 0x2550UL
#endif

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
static Q9_u16 Q9M_GetU16(Q9_u32 addr) { return *(volatile Q9_u16 *)addr; }
static void   Q9M_SetU16(Q9_u32 addr, Q9_u16 value) { *(volatile Q9_u16 *)addr = value; }
static Q9_u8  Q9M_GetU8(Q9_u32 addr) { return *(volatile Q9_u8 *)addr; }
static void   Q9M_SetU8(Q9_u32 addr, Q9_u8 value) { *(volatile Q9_u8 *)addr = value; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ListUnlink / Q9M_ListAppend
// Description:  Remove a node from / append a node to a circular double-linked list (links at
//               +$30/+$34).
// Parameter:    Q9_u32 sentinel                  list head (append only)
//               Q9_u32 node                      node
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ListUnlink(Q9_u32 node)
{
    Q9_u32 next = Q9M_GetU32(node + Q9M_READYQ_NEXT_OFF);
    Q9_u32 prev = Q9M_GetU32(node + Q9M_READYQ_PREV_OFF);

    Q9M_SetU32(prev + Q9M_READYQ_NEXT_OFF, next);
    Q9M_SetU32(next + Q9M_READYQ_PREV_OFF, prev);
}

static void Q9M_ListAppend(Q9_u32 sentinel, Q9_u32 node)
{
    Q9_u32 tail = Q9M_GetU32(sentinel + Q9M_READYQ_PREV_OFF);

    Q9M_SetU32(node + Q9M_READYQ_NEXT_OFF, sentinel);
    Q9M_SetU32(node + Q9M_READYQ_PREV_OFF, tail);
    Q9M_SetU32(tail + Q9M_READYQ_NEXT_OFF, node);
    Q9M_SetU32(sentinel + Q9M_READYQ_PREV_OFF, node);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedInsert
// Description:  Appends a process to the active queue with age = priority (also used for a newly
//               created process). The state is not changed.
// Parameter:    Q9_u32 desc                      process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SchedInsert(Q9_u32 desc)
{
    Q9M_SetU16(desc + Q9M_PROCDESC_AGE_OFF, (Q9_u16)Q9M_GetU8(desc + Q9M_PROCDESC_PRIORITY_OFF));
    Q9M_ListAppend(Q9M_READYQ_SENTINEL_ADDR, desc);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedRemove
// Description:  Takes a queued process out of the active queue again (Q$DFork: the child is
//               built and queued by Q9M_ProcFork before the debugger takes it over stopped).
// Parameter:    Q9_u32 desc                      process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SchedRemove(Q9_u32 desc)
{
    if (desc != 0)
        Q9M_ListUnlink(desc);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedCommitPreempt
// Description:  Completes a priority preemption of Q$AProc after the assembler side has saved
//               the frame of the interrupted process: the target becomes current, the old
//               current process goes back to the active queue.
// Parameter:    Q9_u32 target                    process to run
// Return:       Q9_u32                           target, or 0 if nothing changes
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_SchedCommitPreempt(Q9_u32 target)
{
    Q9_u32 current = Q9M_GetU32(Q9_D_PROC);

    if (target == 0 || target == current)
        return 0;
    Q9M_SchedRemove(target);
    if (current != 0)
        Q9M_SchedInsert(current);
    Q9M_SetU32(Q9_D_PROC, target);
    return target;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedSetPriority
// Description:  Sets a new priority. A process waiting in the active queue also gets its age
//               set to it; the running process is not in the queue and keeps its time slice
//               (the new priority counts when it is queued again). No preemption from inside
//               the service.
// Parameter:    Q9_u32 desc                      process descriptor
//               Q9_u16 priority                  new priority
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SchedSetPriority(Q9_u32 desc, Q9_u16 priority)
{
    Q9_u32 node;
    Q9_u8 stored = (Q9_u8)(priority & 0xFFU);

    Q9M_SetU8(desc + Q9M_PROCDESC_PRIORITY_OFF, stored);
    node = Q9M_GetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF);
    while (node != Q9M_READYQ_SENTINEL_ADDR) {
        if (node == desc) {
            Q9M_SetU16(desc + Q9M_PROCDESC_AGE_OFF, (Q9_u16)stored);
            break;
        }
        node = Q9M_GetU32(node + Q9M_READYQ_NEXT_OFF);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedWake
// Description:  Wakes a sleeping process early (Q$Send): out of the sleep queue, state active,
//               into the active queue. A process that is not sleeping is left alone.
// Parameter:    Q9_u32 desc                      process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SchedWake(Q9_u32 desc)
{
    if (desc == 0) {
        return;
    }
    if (Q9M_GetU8(desc + Q9M_PROCDESC_STATE_OFF) != Q9M_PROCDESC_STATE_SLEEPING) {
        return;
    }
    Q9M_ListUnlink(desc);
    Q9M_SetU8(desc + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ACTIVE);
    Q9M_SchedInsert(desc);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_WaitQInsert / Q9M_WaitQRemove / Q9M_SleepQInsert
// Description:  Exported list operations for the wait queue (q9m68k_procend.c) and the sleep
//               queue (q9m68k_procsleep.c).
// Parameter:    Q9_u32 desc                      process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_WaitQInsert(Q9_u32 desc)
{
    Q9M_ListAppend(Q9M_WAITQ_SENTINEL_ADDR, desc);
}

void Q9M_WaitQRemove(Q9_u32 desc)
{
    Q9M_ListUnlink(desc);
}

void Q9M_SleepQInsert(Q9_u32 desc)
{
    Q9M_ListAppend(Q9M_SLEEPQ_SENTINEL_ADDR, desc);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SleepQDecrementAll
// Description:  Once per tick: counts down every sleeping process (q9m68k_procsleep.c stores
//               n - 1). At 0 the process goes active and into the active queue. Sleep(0)
//               entries are never counted; they wait for a signal. The next node is read before
//               a node may be unlinked.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_SleepQDecrementAll(void)
{
    Q9_u32 node = Q9M_GetU32(Q9M_SLEEPQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF);

    while (node != Q9M_SLEEPQ_SENTINEL_ADDR) {
        Q9_u32 next = Q9M_GetU32(node + Q9M_READYQ_NEXT_OFF);
        Q9_u32 ticks = Q9M_GetU32(node + Q9M_PROCDESC_SLEEPTICKS_OFF);

        if (ticks != Q9M_SLEEP_INFINITE) {
            ticks = (ticks == 0) ? 0 : ticks - 1;
            Q9M_SetU32(node + Q9M_PROCDESC_SLEEPTICKS_OFF, ticks);

            if (ticks == 0) {
                Q9M_ListUnlink(node);
                Q9M_SetU8(node + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ACTIVE);
                Q9M_SchedInsert(node);
            }
        }

        node = next;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedGetMinPty / Q9M_SchedSetMinPty / Q9M_SchedGetMaxAge /
//               Q9M_SchedSetMaxAge
// Description:  Access to minimum priority and maximum age for Q$SetSys (q9m68k_setsys.c).
// Parameter:    Q9_u32 value                     new value (set only)
// Return:       Q9_u32                           value (get only)
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_SchedGetMinPty(void) { return (Q9_u32)Q9M_GetU16(Q9M_SCHED_MINPTY_ADDR); }
void   Q9M_SchedSetMinPty(Q9_u32 value) { Q9M_SetU16(Q9M_SCHED_MINPTY_ADDR, (Q9_u16)value); }
Q9_u32 Q9M_SchedGetMaxAge(void) { return (Q9_u32)Q9M_GetU16(Q9M_SCHED_MAXAGE_ADDR); }
void   Q9M_SchedSetMaxAge(Q9_u32 value) { Q9M_SetU16(Q9M_SCHED_MAXAGE_ADDR, (Q9_u16)value); }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedAgeAll
// Description:  Ages every process in the active queue by one. The running process is not in
//               the queue, so "all others" is simply the whole queue.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_SchedAgeAll(void)
{
    Q9_u32 node = Q9M_GetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF);
    Q9_u16 maxAge = Q9M_GetU16(Q9M_SCHED_MAXAGE_ADDR);

    while (node != Q9M_READYQ_SENTINEL_ADDR) {
        uint16_t pty = (uint16_t)Q9M_GetU8(node + Q9M_PROCDESC_PRIORITY_OFF);
        uint16_t age = (uint16_t)Q9M_GetU16(node + Q9M_PROCDESC_AGE_OFF);

        if (maxAge == 0U || pty < maxAge) {
            uint16_t nextAge = q9k_sched_age_step(pty, age, 0U, (uint16_t)maxAge);
            if (nextAge != age)
                Q9M_SetU16(node + Q9M_PROCDESC_AGE_OFF, (Q9_u16)nextAge);
        }

        node = Q9M_GetU32(node + Q9M_READYQ_NEXT_OFF);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedPickHighestAge
// Description:  Takes the process with the highest age out of the active queue (on equal age
//               the first in the queue). A process below the minimum priority is skipped but
//               stays queued; it is chosen again once its priority is high enough.
// Parameter:    none
// Return:       Q9_u32                           process descriptor, 0 if none can run
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_SchedPickHighestAge(void)
{
    Q9_u32 node = Q9M_GetU32(Q9M_READYQ_SENTINEL_ADDR + Q9M_READYQ_NEXT_OFF);
    Q9_u32 best = 0;
    Q9_u16 bestAge = 0;

    Q9_u16 minPty = Q9M_GetU16(Q9M_SCHED_MINPTY_ADDR);

    while (node != Q9M_READYQ_SENTINEL_ADDR) {
        Q9_u16 age = Q9M_GetU16(node + Q9M_PROCDESC_AGE_OFF);

        if (minPty == 0
            || (Q9_u16)Q9M_GetU8(node + Q9M_PROCDESC_PRIORITY_OFF) >= minPty) {
            if (best == 0 || age > bestAge) {
                best = node;
                bestAge = age;
            }
        }

        node = Q9M_GetU32(node + Q9M_READYQ_NEXT_OFF);
    }

    if (best != 0)
        Q9M_ListUnlink(best);

    return best;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedHoldSwitch
// Description:  Tells whether a switch away from the running process must wait because it is
//               inside a service of the I/O manager or a file manager (pre-emption counter at
//               $3AC > 0). Then the slice is set to 0, so the first tick after the service
//               switches. Ended and idle processes never hold.
// Parameter:    Q9_u32 current                   running process, 0 = none
// Return:       int                              1 = no switch now, 0 = a switch may happen
//-------------------------------------------------------------------------------------------------
int Q9M_SchedHoldSwitch(Q9_u32 current)
{
    Q9_u8 state;

    if (current == 0)
        return 0;
    state = Q9M_GetU8(current + Q9M_PROCDESC_STATE_OFF);
    if (state == Q9M_PROCDESC_STATE_ZOMBIE || state == Q9M_PROCDESC_STATE_IDLE ||
        Q9M_GetU32(current + Q9M_PROCDESC_PREEMPT_OFF) == 0UL)
        return 0;
    Q9M_SetU16(Q9M_SCHED_SLICE_ADDR, 0);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedReschedule
// Description:  Called once per tick by Q9M_TimerIRQHandler after it has saved the registers of
//               the interrupted process and its stack pointer. Ages the queue, counts down the
//               sleepers, runs the alarms and then the clock (an absolute alarm must see the
//               time that was valid when it was set). At the end of the time slice the oldest
//               process is chosen; the current one goes back to the queue unless it is a zombie
//               (ended, not yet collected by Q$Wait) or the idle descriptor, which is reached
//               only through its own cell.
// Parameter:    none
// Return:       Q9_u32                           0 = no switch (restore the same process),
//                                                else the process to start (its saved stack
//                                                pointer is loaded by the caller)
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_SchedReschedule(void)
{
    Q9_u32 current = Q9M_GetU32(Q9_D_PROC);
    Q9_u16 slice;

    Q9M_SchedAgeAll();
    Q9M_SleepQDecrementAll();
    Q9M_AlarmTick();
    Q9M_ClockTick();

    if (Q9M_GetU32(Q9M_SCHED_NOSWITCH_ADDR) != 0UL)
        return 0;               // interrupted code is an interrupt handler: no switch

    slice = Q9M_GetU16(Q9M_SCHED_SLICE_ADDR);
    if (slice > 0) {
        Q9M_SetU16(Q9M_SCHED_SLICE_ADDR, (Q9_u16)(slice - 1));
        return 0;
    }
    if (Q9M_SchedHoldSwitch(current))
        return 0;               // inside a manager service: switch after it

    {
        Q9_u32 next = Q9M_SchedPickHighestAge();

        Q9M_SetU16(Q9M_SCHED_SLICE_ADDR, Q9M_SCHED_TSLICE);

        if (next == 0)
            return 0;           // nobody else ready: the same process continues

        if (current != 0 &&
            Q9M_GetU8(current + Q9M_PROCDESC_STATE_OFF) != Q9M_PROCDESC_STATE_ZOMBIE &&
            Q9M_GetU8(current + Q9M_PROCDESC_STATE_OFF) != Q9M_PROCDESC_STATE_IDLE)
            Q9M_SchedInsert(current);

        Q9M_SetU32(Q9_D_PROC, next);
        return next;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedFirstPick
// Description:  Chooses the next process when there is no current one to queue again (first
//               process at boot, after Q$Exit, Q$Wait, Q$Sleep). Clears the minimum priority
//               cell (it is not covered by the early clearing of the system globals) and loads a
//               full time slice, otherwise the first tick would switch at once.
// Parameter:    none
// Return:       Q9_u32                           process descriptor, 0 if none is ready
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_SchedFirstPick(void)
{
    Q9_u32 first;

    Q9M_SetU16(Q9M_SCHED_MINPTY_ADDR, 0);
    first = Q9M_SchedPickHighestAge();

    if (first != 0) {
        Q9M_SetU32(Q9_D_PROC, first);
        Q9M_SetU16(Q9M_SCHED_SLICE_ADDR, Q9M_SCHED_TSLICE);
    }

    return first;
}
