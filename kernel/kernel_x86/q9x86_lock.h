//-------------------------------------------------------------------------------------------------
// File:         q9x86_lock.h
//
// Description:  Kernel locks for system modules and drivers (Q$Crlk, Q$Acqlk, Q$Caqlk, Q$Rellk,
//               Q$Dellk, Q$Ddlk, Q$Waitlk).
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

#ifndef Q9X86_LOCK_H
#define Q9X86_LOCK_H

#include <stdint.h>

/* Install the lock services in the system-state table. */
void Q9X_LockInstall(void);

/* Take a Q9 descriptor out of the waiter ring of a lock it is
 * queued on (nothing when it is not queued); before it is freed. */
void Q9X_LockDequeue(uint8_t *desc);

#endif /* Q9X86_LOCK_H */
