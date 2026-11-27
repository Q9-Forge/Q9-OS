//-------------------------------------------------------------------------------------------------
// File:         q9m68k_icpt.c
//
// Description:  Running signal intercept routines, Q$RTE (callcode $1E) and Q$SigReset
//               (callcode $63). Q$Icpt itself (registering the routine) is in
//               q9m68k_procsleep.c.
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
// 26-11-26| 0.11| Q$RTE returns to the frame recorded at delivery (not saved SP + 68)      | cla
// 26-11-27| 0.12| Programs in user mode: second link word keeps the user stack pointer     | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Q$Icpt      in:  A0 = intercept routine, A6 = data area;  out: D0 = number of pending signals
// Q$RTE       no registers. Ends the intercept routine; if more signals are pending, the
//             routine runs again until none is left.
// Q$SigReset  no registers. Drops the saved context instead of returning with Q$RTE.
// The intercept routine gets D1.w = signal code, A6 = data area.
//
// Delivery needs no extra memory: a process that is not running has its full state on its own
// stack (registers and exception frame, 68 bytes), and the saved stack pointer in the
// descriptor points to it. Delivery puts a link word and a second such frame below it that
// enters the intercept routine, and points the saved stack pointer there:
//
//      higher addresses
//      [ frame of the interrupted main program ]   <- old saved SP = return frame
//      [ link: previous return frame (4 bytes) ]
//      [ link: user stack pointer (4 bytes)    ]
//      [ frame of the intercept routine        ]   <- new saved SP
//      lower addresses (the stack grows down)
//
// The frames lie on the system stack of the process. A program runs in user mode: the routine
// starts in the mode of the main program and, in user mode, on the same user stack (P$usp);
// Q$RTE gives the main program its user stack pointer back from the second link word. The return frame is kept in the descriptor:
// the saved SP cannot tell it, because every process switch inside the routine (timer, a
// blocking call) overwrites the saved SP with a deeper value. Q$RTE takes the return frame
// from the descriptor and the previous one from the link word (nested intercepts). A counter
// of nested intercepts tells whether there is a frame to return from at all.
//
// Limit: only a process that is not running gets the frame. The running process has its state
// in the CPU registers; a signal to it is stored and delivered at the next process switch. A
// signal from an interrupt to the process it interrupted is not delivered at once yet.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

extern void Q9M_SetFrameReg(Q9_u32 frameBase, Q9_u32 index, Q9_u32 value);
extern Q9_u32 Q9M_GetFrameReg(Q9_u32 frameBase, Q9_u32 index);

#ifndef Q9_D_PROC
#define Q9_D_PROC 0x04CUL
#endif

#ifndef Q9M_PROCDESC_SAVEDSP_OFF
#define Q9M_PROCDESC_SAVEDSP_OFF 0x08UL
#endif
#ifndef Q9M_PROCDESC_SIGNAL_OFF
#define Q9M_PROCDESC_SIGNAL_OFF  0x26UL   // pending signal
#define Q9M_PROCDESC_SIGVEC_OFF  0x28UL   // intercept routine
#define Q9M_PROCDESC_SIGDAT_OFF  0x2CUL   // intercept data area
#endif

// Counter of nested intercepts (frames stacked by delivery); a kernel field in the descriptor.
#ifndef Q9M_PROCDESC_ICPTDEPTH_OFF
#define Q9M_PROCDESC_ICPTDEPTH_OFF 0x1CCUL
#endif
// Frame the next Q$RTE returns to (0 = none); a kernel field in the descriptor.
#ifndef Q9M_PROCDESC_ICPTFRAME_OFF
#define Q9M_PROCDESC_ICPTFRAME_OFF 0x1D8UL
#endif

// Frame layout, the same as in q9m68k_firstproc.c (a difference here once crashed Q$Chain).
#ifndef Q9M_PROCDESC_REGSAVE_SIZE
#define Q9M_PROCDESC_REGSAVE_SIZE 60UL
#endif
#ifndef Q9M_EXCFRAME_SR_OFF
#define Q9M_EXCFRAME_SR_OFF     0x00UL
#define Q9M_EXCFRAME_PC_OFF     0x02UL
#define Q9M_EXCFRAME_FMTVEC_OFF 0x06UL
#endif
#ifndef Q9M_EXCFRAME_SIZE
#define Q9M_EXCFRAME_SIZE 8UL
#endif
#ifndef Q9M_FAKEFRAME_SIZE
#define Q9M_FAKEFRAME_SIZE (Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_SIZE)
#endif
// Link word above the routine's frame, and the room a delivery needs below the saved SP
// (Q9M_IcptFrameGap in q9m68k_entry.a must match). The link word lies on the process stack and
// is accessed like a frame register (exactly 4 bytes, also in the host tests).
#define Q9M_ICPT_LINK_SIZE 8UL
#ifndef Q9M_IcptSetLink
#define Q9M_IcptSetLink(frame, value) Q9M_SetFrameReg((frame) - 4UL, 0UL, (value))
#define Q9M_IcptGetLink(frame)        Q9M_GetFrameReg((frame) - 4UL, 0UL)
#endif
#ifndef Q9M_IcptSetUsp
#define Q9M_IcptSetUsp(frame, value)  Q9M_SetFrameReg((frame) - 8UL, 0UL, (value))
#define Q9M_IcptGetUsp(frame)         Q9M_GetFrameReg((frame) - 8UL, 0UL)
#endif
#ifndef Q9M_ICPT_FRAME_GAP
#define Q9M_ICPT_FRAME_GAP (Q9M_FAKEFRAME_SIZE + Q9M_ICPT_LINK_SIZE)
#endif
#ifndef Q9M_INITIAL_SR
#define Q9M_INITIAL_SR 0x2000U
#endif

// Register indexes in the saved set (movem.l d0-d7/a0-a6).
#define Q9M_FRAMEREG_D1 1UL
#define Q9M_FRAMEREG_A6 14UL

// Scratch cells for the assembler bridge (after Q$Chain at $1BA0..$1BCF).
#ifndef Q9M_ICPT_SCRATCH_OK
#define Q9M_ICPT_SCRATCH_OK    0x1BD0UL // Q9_u32: 0/1
#define Q9M_ICPT_SCRATCH_ERROR 0x1BD4UL // Q9_u32: D1.w out on error
#define Q9M_ICPT_SCRATCH_DEPTH 0x1BD8UL // Q9_u32: depth after the operation
#endif

#ifndef Q9M_E_BPADDR
#define Q9M_E_BPADDR 0xD2U
#endif

#ifndef Q9M_CELL_ACCESSORS_PROVIDED
static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
#endif
#ifndef Q9M_ICPT_SHORT_ACCESSORS
static Q9_u16 Q9M_GetU16(Q9_u32 addr) { return *(volatile Q9_u16 *)addr; }
static void   Q9M_SetU16(Q9_u32 addr, Q9_u16 value) { *(volatile Q9_u16 *)addr = value; }
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_IcptDeliver
// Description:  Puts a link word and an intercept frame below the saved state of a process
//               and records that state as the return frame. The frame takes the registers of
//               the main program and sets only D1 (signal) and A6 (data area). The signal counts
//               as taken: it is cleared in the descriptor, otherwise the next Q$RTE would run
//               the routine twice for it. The caller must make sure that desc is not the
//               running process.
// Parameter:    Q9_u32 desc                      process descriptor
//               Q9_u16 signal                    signal code
// Return:       int                              1 if delivered; 0 if the process has no
//                                                routine or no saved state
//-------------------------------------------------------------------------------------------------
int Q9M_IcptDeliver(Q9_u32 desc, Q9_u16 signal)
{
    Q9_u32 vector, oldFrame, newFrame;

    if (desc == 0UL)
        return 0;

    vector = Q9M_GetU32(desc + Q9M_PROCDESC_SIGVEC_OFF);
    if (vector == 0UL)
        return 0;                    // no intercept routine

    oldFrame = Q9M_GetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF);
    if (oldFrame == 0UL)
        return 0;                    // no saved state

    // Below the old frame, which must stay intact until Q$RTE takes it back; the link word in
    // between keeps the previous return frame for nested intercepts.
    newFrame = oldFrame - Q9M_ICPT_FRAME_GAP;
    Q9M_IcptSetLink(oldFrame, Q9M_GetU32(desc + Q9M_PROCDESC_ICPTFRAME_OFF));
    Q9M_IcptSetUsp(oldFrame, Q9M_GetU32(desc + Q9M_PROCDESC_USP_OFF));

    {
        Q9_u32 i;
        for (i = 0UL; i < 15UL; i++)
            Q9M_SetFrameReg(newFrame, i, Q9M_GetFrameReg(oldFrame, i));
    }
    Q9M_SetFrameReg(newFrame, Q9M_FRAMEREG_D1, (Q9_u32)signal);
    Q9M_SetFrameReg(newFrame, Q9M_FRAMEREG_A6,
                    Q9M_GetU32(desc + Q9M_PROCDESC_SIGDAT_OFF));

    // Mode of the main program (user or supervisor), interrupt mask 0.
    Q9M_SetU16(newFrame + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_SR_OFF,
               (Q9_u16)(Q9M_GetU16(oldFrame + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_SR_OFF) &
                        0x2000U));
    Q9M_SetU32(newFrame + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF,
               vector);
    Q9M_SetU16(newFrame + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_FMTVEC_OFF, 0U);

    Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF, newFrame);
    Q9M_SetU32(desc + Q9M_PROCDESC_ICPTFRAME_OFF, oldFrame);
    Q9M_SetU32(desc + Q9M_PROCDESC_ICPTDEPTH_OFF,
               Q9M_GetU32(desc + Q9M_PROCDESC_ICPTDEPTH_OFF) + 1UL);

    Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0U);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_IcptPop
// Description:  The part of Q$RTE that returns to the recorded frame, without delivering a
//               further signal. The kernel path needs it separately: a new frame would be built
//               below the return frame, where the stack of the intercept routine and the C call
//               chain of Q$RTE are still in use. Q9M_SysFRTE (q9m68k_entry.a) therefore
//               delivers only after it has switched to the stack of the main program with room
//               below (Q9M_SysRTERedeliverImpl).
// Parameter:    Q9_u32 desc                      process descriptor
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 ok; 0 if there was no intercept to return
//                                                from (removing a frame then would destroy the
//                                                state of the main program)
//-------------------------------------------------------------------------------------------------
int Q9M_IcptPop(Q9_u32 desc, Q9_u16 *outError)
{
    Q9_u32 depth, frame;

    if (desc == 0UL) {
        *outError = (Q9_u16)Q9M_E_BPADDR;
        return 0;
    }

    depth = Q9M_GetU32(desc + Q9M_PROCDESC_ICPTDEPTH_OFF);
    frame = Q9M_GetU32(desc + Q9M_PROCDESC_ICPTFRAME_OFF);
    if (depth == 0UL || frame == 0UL) {
        *outError = (Q9_u16)Q9M_E_BPADDR;
        return 0;
    }

    // Not the saved SP + 68: a process switch inside the routine has moved the saved SP.
    Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF, frame);
    Q9M_SetU32(desc + Q9M_PROCDESC_USP_OFF, Q9M_IcptGetUsp(frame));
    Q9M_SetU32(desc + Q9M_PROCDESC_ICPTFRAME_OFF, Q9M_IcptGetLink(frame));
    Q9M_SetU32(desc + Q9M_PROCDESC_ICPTDEPTH_OFF, depth - 1UL);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_IcptReturn
// Description:  Q$RTE for a process that is not running (host test path): removes the top
//               frame and, if a signal is still pending, delivers it right away.
// Parameter:    Q9_u32 desc                      process descriptor
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 ok, 0 no intercept to return from
//-------------------------------------------------------------------------------------------------
int Q9M_IcptReturn(Q9_u32 desc, Q9_u16 *outError)
{
    Q9_u16 pending;

    if (!Q9M_IcptPop(desc, outError))
        return 0;

    pending = Q9M_GetU16(desc + Q9M_PROCDESC_SIGNAL_OFF);
    if (pending != 0U)
        (void)Q9M_IcptDeliver(desc, pending);

    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_IcptReset
// Description:  Q$SigReset: drops the saved intercept context. A program that leaves its
//               intercept routine with longjmp() needs it, or a frame would remain on the stack
//               for every signal. A call without an open intercept does nothing (no error).
// Parameter:    Q9_u32 desc                      process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_IcptReset(Q9_u32 desc)
{
    if (desc == 0UL)
        return;
    Q9M_SetU32(desc + Q9M_PROCDESC_ICPTDEPTH_OFF, 0UL);
    Q9M_SetU32(desc + Q9M_PROCDESC_ICPTFRAME_OFF, 0UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysRTEImpl
// Description:  Bridge for Q$RTE: removes the top frame. A further pending signal is delivered
//               later by Q9M_SysRTERedeliverImpl (see Q9M_IcptPop).
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysRTEImpl(void)
{
    Q9_u16 err = 0U;
    Q9_u32 desc = Q9M_GetU32(Q9_D_PROC);

    Q9M_SetU32(Q9M_ICPT_SCRATCH_OK, 0UL);
    if (!Q9M_IcptPop(desc, &err)) {
        Q9M_SetU32(Q9M_ICPT_SCRATCH_ERROR, (Q9_u32)err);
        return;
    }
    Q9M_SetU32(Q9M_ICPT_SCRATCH_DEPTH,
               Q9M_GetU32(desc + Q9M_PROCDESC_ICPTDEPTH_OFF));
    Q9M_SetU32(Q9M_ICPT_SCRATCH_OK, 1UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysRTERedeliverImpl
// Description:  Called by Q9M_SysFRTE after it has switched to the stack of the main program:
//               delivers a further pending signal (link word and frame below the saved SP, kept
//               free by Q9M_IcptFrameGap).
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysRTERedeliverImpl(void)
{
    Q9_u32 desc = Q9M_GetU32(Q9_D_PROC);
    Q9_u16 pending = Q9M_GetU16(desc + Q9M_PROCDESC_SIGNAL_OFF);

    if (pending != 0U)
        (void)Q9M_IcptDeliver(desc, pending);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSigResetImpl
// Description:  Bridge for Q$SigReset.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSigResetImpl(void)
{
    Q9M_IcptReset(Q9M_GetU32(Q9_D_PROC));
    Q9M_SetU32(Q9M_ICPT_SCRATCH_DEPTH, 0UL);
    Q9M_SetU32(Q9M_ICPT_SCRATCH_OK, 1UL);
}
