//-------------------------------------------------------------------------------------------------
// File:         q9m68k_nproc.c
//
// Description:  Q$NProc (callcode $2D, system state): starts the next process of the active
//               queue. The caller is not queued again; a driver or manager that wants to be
//               continued must put itself on a queue before the call. With no process ready
//               the assembler side goes the same way as Q$Sema and Ev$Wait (Q$Panic with
//               K$Idle).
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
// Q$NProc   in:  nothing
//           out: does not return to the caller; error: carry set, D1.w = error number
//
// Q9M_SysNProc (q9m68k_entry.a) saves the registers and the stack pointer of the caller first,
// because the usual caller is continued later. This file is linked at the end on purpose: new
// code in an early file moves all later ones and can push a 16-bit branch out of range.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;

extern Q9_u32 Q9M_SchedFirstPick(void);   // q9m68k_sched.c

#ifndef Q9M_NPROC_SCRATCH_NEXT
#define Q9M_NPROC_SCRATCH_NEXT 0x1E50UL // Q9_u32: next process (out)
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SetU32
// Description:  Writes a long to an absolute address.
// Parameter:    Q9_u32 addr                      address
//               Q9_u32 value                     value
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_SetU32(Q9_u32 addr, Q9_u32 value)
{
    *(volatile Q9_u32 *)addr = value;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysNProcImpl
// Description:  C part of Q$NProc, called after the assembler side has saved the caller. Picks
//               the first ready process; Q9M_SchedFirstPick also makes it the current process
//               and reloads its time slice.
// Parameter:    none
// Return:       void; the scratch cell Q9M_NPROC_SCRATCH_NEXT holds the process or 0 (none
//               ready)
//-------------------------------------------------------------------------------------------------
void Q9M_SysNProcImpl(void)
{
    Q9M_SetU32(Q9M_NPROC_SCRATCH_NEXT, Q9M_SchedFirstPick());
}
