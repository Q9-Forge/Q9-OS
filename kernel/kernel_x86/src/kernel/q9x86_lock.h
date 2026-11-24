/*
 * File:        q9x86_lock.h
 * Description: Kernel locks for system modules and drivers (Q$Crlk,
 *              Q$Acqlk, Q$Caqlk, Q$Rellk, Q$Dellk, Q$Ddlk, Q$Waitlk).
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-15
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-15  fbl   Initial version.
 *   2    2026-11-15  fbl   Q9X_LockDequeue.
 */

#ifndef Q9X86_LOCK_H
#define Q9X86_LOCK_H

#include <stdint.h>

/* Install the lock services in the system-state table. */
void Q9X_LockInstall(void);

/* Take a Q9 descriptor out of the waiter ring of a lock it is
 * queued on (nothing when it is not queued); before it is freed. */
void Q9X_LockDequeue(uint8_t *desc);

#endif /* Q9X86_LOCK_H */
