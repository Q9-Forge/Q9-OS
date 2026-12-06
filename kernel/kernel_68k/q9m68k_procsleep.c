//-------------------------------------------------------------------------------------------------
// File:         q9m68k_procsleep.c
//
// Description:  Sleeping and signals: Q$Sleep ($0A), Q$Send ($08), Q$SigMask ($57) and Q$Icpt
//               ($09, registering the intercept routine; running it is in q9m68k_icpt.c).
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
// 26-12-06| 0.11| Delegate 1/256 s tick conversion to kernel_common/q9k_time               | gud
// 26-12-06| 0.12| Delegate signal maskability check to kernel_common/q9k_sig               | gud
//---------+-----+--------------------------------------------------------------------------+------
//
// Q$Sleep   in:  D0.l = ticks (bit 31 set: the low 31 bits are 1/256 seconds)
//           out: D0.l = ticks left (always 0 here)
//           - Sleep(0) sleeps until a signal arrives.
//           - Sleep(1) only gives up the time slice: back to the active queue at once.
//           - Sleep(n >= 2) puts the process to the active queue after n - 1 ticks.
//           - The timer always runs, so the "no clock" error cannot happen.
//           - Q$Sleep always switches the process; the assembler side (Q9M_SysFSleep) always
//             saves all registers.
// Q$Send    in:  D0.w = process id, D1.w = signal code;  error: $E0 (no such process)
// Q$SigMask in:  D0.l = 0, D1.l = 0 clear, 1 set/increment, -1 decrement
// Q$Icpt    in:  A0 = intercept routine, A6 = its data pointer;  out: D0 = pending signals

#include "q9m68k_config.h"
#include "q9k_time.h"
#include "q9k_sig.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

extern void   Q9M_SchedInsert(Q9_u32 desc);    // q9m68k_sched.c
extern void   Q9M_SleepQInsert(Q9_u32 desc);   // q9m68k_sched.c
extern void   Q9M_SchedWake(Q9_u32 desc);      // q9m68k_sched.c: wake a sleeping process
extern Q9_u32 Q9M_ProcLookup(Q9_u16 pid);      // q9m68k_procapi.c: process id to descriptor
extern int    Q9M_IcptDeliver(Q9_u32 desc, Q9_u16 signal);  // q9m68k_icpt.c
extern Q9_u32 Q9M_SchedFirstPick(void);        // q9m68k_sched.c: next process, no current one

// Descriptor field offsets (full layout: q9m68k_firstproc.c).
#ifndef Q9M_PROCDESC_STATE_OFF
#define Q9M_PROCDESC_STATE_OFF      0x1DUL
#endif
#ifndef Q9M_PROCDESC_SLEEPTICKS_OFF
#define Q9M_PROCDESC_SLEEPTICKS_OFF 0x1C4UL
#endif
#ifndef Q9M_PROCDESC_SAVEDSP_OFF
#define Q9M_PROCDESC_SAVEDSP_OFF    0x08UL
#endif

#define Q9M_PROCDESC_STATE_SLEEPING 's'
#ifndef Q9_D_PROC
#define Q9_D_PROC 0x04CUL
#endif

#define Q9M_SLEEP_INFINITE 0xFFFFFFFFUL   // same as q9m68k_sched.c

// Wake-up signal (1): only wakes the process, it is not delivered.
#define Q9M_SIGNAL_WAKE 1U

#define Q9M_TICKS_PER_SEC 100UL

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
static Q9_u8  Q9M_GetU8(Q9_u32 addr)  { return *(volatile Q9_u8 *)addr; }
static void   Q9M_SetU8(Q9_u32 addr, Q9_u8 value)  { *(volatile Q9_u8 *)addr = value; }
static void   Q9M_SetU16(Q9_u32 addr, Q9_u16 value) { *(volatile Q9_u16 *)addr = value; }
static Q9_u16 Q9M_GetU16(Q9_u32 addr) { return *(volatile Q9_u16 *)addr; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SetFrameReg
// Description:  Writes one register of the 60-byte register save area, byte by byte (local
//               copy of the function in q9m68k_firstproc.c; independent of the host width).
// Parameter:    Q9_u32 frameBase                 start of the register save area
//               Q9_u32 regIndex                  0..14 for d0..d7/a0..a6
//               Q9_u32 value                     value
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_SetFrameReg(Q9_u32 frameBase, Q9_u32 regIndex, Q9_u32 value)
{
    Q9_u32 addr = frameBase + regIndex * 4UL;

    Q9M_SetU8(addr + 0, (Q9_u8)(value >> 24));
    Q9M_SetU8(addr + 1, (Q9_u8)(value >> 16));
    Q9M_SetU8(addr + 2, (Q9_u8)(value >> 8));
    Q9M_SetU8(addr + 3, (Q9_u8)value);
}

// Signal fields, needed by Q9M_ProcSleep.
#ifndef Q9M_PROCDESC_SIGNAL_OFF
#define Q9M_PROCDESC_SIGNAL_OFF  0x26UL     // pending signal (word)
#endif
#ifndef Q9M_PROCDESC_SIGLVL_OFF
#define Q9M_PROCDESC_SIGLVL_OFF  0x210UL    // signal mask level (byte)
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcSleep
// Description:  Q$Sleep. The signal mask of the caller is cleared; if a signal is already
//               pending, the call returns at once into the intercept routine (a shell masks
//               signals, asks for a key signal and sleeps; the key signal must then wake it).
//               D0 of the caller is set to 0 before it is queued.
// Parameter:    Q9_u32 callerDesc                process descriptor of the caller
//               Q9_u32 ticksIn                   D0.l of the caller
// Return:       Q9_u32                           next process to run, 0 if none is ready
//                                                (the assembler side then goes idle)
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcSleep(Q9_u32 callerDesc, Q9_u32 ticksIn)
{
    Q9_u32 ticks;
    Q9_u32 frameBase;

    ticks = (Q9_u32)q9k_time_interval_to_ticks_floor((uint32_t)ticksIn,
                                                     (uint32_t)Q9M_TICKS_PER_SEC);

    frameBase = Q9M_GetU32(callerDesc + Q9M_PROCDESC_SAVEDSP_OFF);
    Q9M_SetFrameReg(frameBase, 0, 0);

    Q9M_SetU8(callerDesc + Q9M_PROCDESC_SIGLVL_OFF, 0);
    {
        Q9_u16 pending = Q9M_GetU16(callerDesc + Q9M_PROCDESC_SIGNAL_OFF);
        if (pending != 0) {
            Q9M_SchedInsert(callerDesc);
            (void)Q9M_IcptDeliver(callerDesc, pending);
            return Q9M_SchedFirstPick();
        }
    }

    if (ticks == 0) {
        Q9M_SetU8(callerDesc + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_SLEEPING);
        Q9M_SetU32(callerDesc + Q9M_PROCDESC_SLEEPTICKS_OFF, Q9M_SLEEP_INFINITE);
        Q9M_SleepQInsert(callerDesc);
    } else if (ticks == 1) {
        // Only give up the time slice; the state stays active.
        Q9M_SchedInsert(callerDesc);
    } else {
        Q9M_SetU8(callerDesc + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_SLEEPING);
        Q9M_SetU32(callerDesc + Q9M_PROCDESC_SLEEPTICKS_OFF, ticks - 1);
        Q9M_SleepQInsert(callerDesc);
    }

    return Q9M_SchedFirstPick();   // the caller never continues directly
}

// Scratch cells for Q9M_SysFSleep (after the sleep queue sentinel at $12F0 and its $38 bytes,
// q9m68k_sched.c).
#ifndef Q9M_SLEEP_SCRATCH_TICKSIN
#define Q9M_SLEEP_SCRATCH_TICKSIN 0x1328UL   // Q9_u32: D0.l in
#endif
#ifndef Q9M_SLEEP_SCRATCH_NEXT
#define Q9M_SLEEP_SCRATCH_NEXT    0x132CUL   // Q9_u32: next descriptor out
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSleepImpl
// Description:  Bridge from Q9M_SysFSleep to Q9M_ProcSleep.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSleepImpl(void)
{
    Q9_u32 callerDesc = Q9M_GetU32(Q9_D_PROC);
    Q9_u32 ticksIn = Q9M_GetU32(Q9M_SLEEP_SCRATCH_TICKSIN);
    Q9_u32 next = Q9M_ProcSleep(callerDesc, ticksIn);

    Q9M_SetU32(Q9M_SLEEP_SCRATCH_NEXT, next);
}

// Q$Send is also called by drivers from their interrupt routine, through the system dispatch
// table, to wake a process that waits for input.
#ifndef Q9M_SEND_SCRATCH_PID
#endif
#ifndef Q9M_SIGNAL_KILL
#define Q9M_SIGNAL_KILL 0U                  // kill signal
#endif

// Scratch cells for Q$SigMask (after the Q$FindPD block $1970..$1980, q9m68k_iopath.c).
#ifndef Q9M_SIGMASK_SCRATCH_LEVEL
#define Q9M_SIGMASK_SCRATCH_LEVEL   0x1988UL // Q9_u32: D1.l in
#define Q9M_SIGMASK_SCRATCH_ERROR   0x198CUL // Q9_u32: D1.w out on error
#define Q9M_SIGMASK_SCRATCH_SUCCESS 0x1990UL // Q9_u32: 0/1
#endif
#ifndef Q9M_PROCDESC_SIGVEC_OFF
#define Q9M_PROCDESC_SIGVEC_OFF  0x28UL    // intercept routine (long)
#endif
#ifndef Q9M_PROCDESC_SIGDAT_OFF
#define Q9M_PROCDESC_SIGDAT_OFF  0x2CUL    // intercept data pointer (long)
#endif

// Scratch cells for Q$Icpt (after the Q$SigMask block).
#ifndef Q9M_ICPT_SCRATCH_VEC
#define Q9M_ICPT_SCRATCH_VEC     0x1998UL  // Q9_u32: A0 in
#define Q9M_ICPT_SCRATCH_DAT     0x199CUL  // Q9_u32: A6 in
#define Q9M_ICPT_SCRATCH_PENDING 0x19A0UL  // Q9_u32: D0.l out
#endif
#ifndef Q9M_SEND_SCRATCH_PID
#define Q9M_SEND_SCRATCH_PID     0x1608UL   // Q9_u32: D0.w in
#define Q9M_SEND_SCRATCH_SIGNAL  0x160CUL   // Q9_u32: D1.w in
#define Q9M_SEND_SCRATCH_ERROR   0x1610UL   // Q9_u32: D1.w out on error
#define Q9M_SEND_SCRATCH_SUCCESS 0x1614UL   // Q9_u32: 0 = failure, 1 = ok
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcSend
// Description:  Q$Send. The signal code is stored in the descriptor, except the wake-up signal:
//               it only means "continue" (a driver uses it to wake a reader), and storing it
//               would make the woken read end with "error" 1. A masked receiver is not woken;
//               the signal waits until the mask opens. The kill and wake-up signals pass any
//               mask. A receiver that is not running and has an intercept routine gets it run
//               (q9m68k_icpt.c); for the running process the signal is delivered later.
// Parameter:    Q9_u16 pid                       receiver
//               Q9_u16 signal                    signal code
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcSend(Q9_u16 pid, Q9_u16 signal, Q9_u16 *outError)
{
    Q9_u32 desc;

    *outError = 0;

    desc = Q9M_ProcLookup(pid);
    if (desc == 0) {
        *outError = 0x00E0U;      // no such process
        return 0;
    }
    if (!q9k_sig_is_wakeup((uint16_t)signal)) {
        Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, signal);
    }

    if (q9k_sig_is_maskable((uint16_t)signal)
        && Q9M_GetU8(desc + Q9M_PROCDESC_SIGLVL_OFF) != 0) {
        return 1;                 // masked: stays pending
    }

    if (!q9k_sig_is_wakeup((uint16_t)signal) && desc != Q9M_GetU32(Q9_D_PROC)) {
        (void)Q9M_IcptDeliver(desc, signal);
    }

    Q9M_SchedWake(desc);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcSigMask
// Description:  Q$SigMask. The mask is a counter (nested critical sections each close and open
//               it), kept in the descriptor. When it reaches 0 and a signal is pending, the
//               process is woken. Only one signal can be pending: a later one replaces an
//               earlier one while the mask is set.
// Parameter:    Q9_u32 level                     0 clear, -1 decrement, else increment
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 without a current process
//-------------------------------------------------------------------------------------------------
int Q9M_ProcSigMask(Q9_u32 level, Q9_u16 *outError)
{
    Q9_u32 desc = Q9M_GetU32(Q9_D_PROC);
    Q9_u8 lvl;

    *outError = 0;

    if (desc == 0) {
        *outError = 0x00E0U;      // no current process
        return 0;
    }

    lvl = Q9M_GetU8(desc + Q9M_PROCDESC_SIGLVL_OFF);

    if (level == 0UL) {
        lvl = 0;
    } else if (level == 0xFFFFFFFFUL) {       // -1
        if (lvl > 0)
            lvl--;
    } else {
        if (lvl < 255)
            lvl++;
    }

    Q9M_SetU8(desc + Q9M_PROCDESC_SIGLVL_OFF, lvl);

    if (lvl == 0 && Q9M_GetU16(desc + Q9M_PROCDESC_SIGNAL_OFF) != 0) {
        Q9M_SchedWake(desc);      // mask open and a signal pending: deliver now
    }
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSigMaskImpl / Q9M_SysSendImpl
// Description:  Bridges from the assembler entries through the scratch cells.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSigMaskImpl(void)
{
    Q9_u16 err = 0;

    if (Q9M_ProcSigMask(Q9M_GetU32(Q9M_SIGMASK_SCRATCH_LEVEL), &err)) {
        Q9M_SetU32(Q9M_SIGMASK_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_SIGMASK_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_SIGMASK_SCRATCH_SUCCESS, 0UL);
    }
}

void Q9M_SysSendImpl(void)
{
    Q9_u16 err = 0;
    int ok = Q9M_ProcSend((Q9_u16)Q9M_GetU32(Q9M_SEND_SCRATCH_PID),
                          (Q9_u16)Q9M_GetU32(Q9M_SEND_SCRATCH_SIGNAL),
                          &err);

    Q9M_SetU32(Q9M_SEND_SCRATCH_ERROR, (Q9_u32)err);
    Q9M_SetU32(Q9M_SEND_SCRATCH_SUCCESS, ok ? 1UL : 0UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcIcpt
// Description:  Q$Icpt: stores routine and data pointer in the descriptor. The call cannot
//               fail.
// Parameter:    Q9_u32 vector                    intercept routine
//               Q9_u32 dataPtr                   data pointer passed in A6
// Return:       Q9_u32                           pending signals (0 or 1)
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcIcpt(Q9_u32 vector, Q9_u32 dataPtr)
{
    Q9_u32 desc = Q9M_GetU32(Q9_D_PROC);

    if (desc == 0)
        return 0;

    Q9M_SetU32(desc + Q9M_PROCDESC_SIGVEC_OFF, vector);
    Q9M_SetU32(desc + Q9M_PROCDESC_SIGDAT_OFF, dataPtr);

    return (Q9M_GetU16(desc + Q9M_PROCDESC_SIGNAL_OFF) != 0) ? 1UL : 0UL;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysIcptImpl
// Description:  Bridge for Q$Icpt.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysIcptImpl(void)
{
    Q9M_SetU32(Q9M_ICPT_SCRATCH_PENDING,
               Q9M_ProcIcpt(Q9M_GetU32(Q9M_ICPT_SCRATCH_VEC),
                            Q9M_GetU32(Q9M_ICPT_SCRATCH_DAT)));
}
