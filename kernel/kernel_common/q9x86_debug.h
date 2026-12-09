//-------------------------------------------------------------------------------------------------
// File:         q9x86_debug.h
//
// Description:  Debugger interface of the kernel as in Q9: processes under debugger control
//               (Q$Dfork, Q$Dforkm, Q$Dattach), run by the debugger with Q$Dexec (trace or hard
//               breakpoints) and ended with Q$Dexit.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_DEBUG_H
#define Q9X86_DEBUG_H

#include <stdint.h>
#include "q9x86_port.h"
#include "q9x86_moddir.h"
#include "q9x86_proc.h"

/* Install Q$Dexec, Q$Dexit, Q$Dattach and the vectors 1 and 3. */
void Q9X_DebugInstall(void);

/* Whether the caller may debug a program with this primary module
 * (Q9_ERR_OK or Q9_ERR_PERMIT). */
uint32_t Q9X_DebugMayDebug(const Q9X_ModDirEntry *entry,
                           const Q9X_Process *caller);

/* The next fork creates a debugged child of the caller (Q$Dfork). */
void Q9X_DebugForkRequest(uint32_t regs, uint32_t fregs);

/* End of that fork (successful or not). */
void Q9X_DebugForkDone(void);

/* Called by every fork before the child is activated; non-zero when the
 * child must not be activated (debugged child, or fork of a debugged
 * process during Q$Dexec). */
int Q9X_DebugForkHook(Q9X_Process *child);

/* Process switch: hard breakpoints of a debugged child are in the code
 * only while it runs; a debugger resumed by a signal stops its child. */
void Q9X_DebugSwitch(Q9X_Process *previous, Q9X_Process *next);

/* Before the current process resumes its own code: a pending stop is
 * carried out. Non-zero when the process stopped. */
int Q9X_DebugUserReturn(void);

/* Exception of a debugged process without a routine for it: it stops
 * for its debugger instead of ending. Non-zero when handled. */
int Q9X_DebugFault(Q9X_Process *p, Q9X_TrapFrame *frame, uint32_t status);

/* Q$Exit of a debugged process: it stops with its status kept. Non-zero
 * when handled. */
int Q9X_DebugExit(Q9X_Process *p, uint32_t status);

/* Signal to a debugged process. Non-zero when handled here. */
int Q9X_DebugSignal(Q9X_Process *target, uint32_t signal, int kill);

/* Q$Chain of a debugged process succeeded: it stops at the new start. */
void Q9X_DebugChained(Q9X_Process *p, Q9X_TrapFrame *frame);

/* A process ends: its debugged children end too, attached processes run
 * on; a debugger waiting for it is told. */
void Q9X_DebugProcessEnd(Q9X_Process *p);

#endif /* Q9X86_DEBUG_H */
