/*
 * File:        q9x86_sema.h
 * Description: Semaphores (Q$Sema) for user and system state. The
 *              semaphore record lives in the caller's memory; waiting
 *              processes are queued through their Q9 descriptors.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-16
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-16  fbl   Initial version.
 */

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
