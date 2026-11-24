//-------------------------------------------------------------------------------------------------
// File:         q9x86_sema.h
//
// Description:  Semaphores (Q$Sema) for user and system state. The semaphore record lives in the
//               caller's memory; waiting processes are queued through their Q9 descriptors.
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

#ifndef Q9X86_SEMA_H
#define Q9X86_SEMA_H

#include "q9x86_proc.h"

/* Install Q$Sema in both service tables. */
void Q9X_SemaInstall(void);

/* End the semaphore wait of a process (signal, kill or end): out of the
 * queue, use count back; its block keeps the "no V" result. Nothing
 * when it does not wait. */
void Q9X_SemaAbort(Q9X_Process *process);

#endif /* Q9X86_SEMA_H */
