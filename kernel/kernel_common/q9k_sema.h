/*-------------------------------------------------------------------------------------------------
 * File:         q9k_sema.h
 *
 * Description:  Portable Q9-System semaphore state/count transitions (Q$Sema) and a generic
 *               Q9K_QLink-backed semaphore (Q9K_Sema), shared by the 68k and x86 kernels (and
 *               ready for ARM64). Plain C89/C11, supports external and header-only linkage.
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_SEMA_H
#define Q9K_SEMA_H

#include "q9k_base.h"
#include "q9k_sched.h"

/* Standard Q$Sema operation codes and record sync word. */
#define Q9K_SEMA_OP_P      1U
#define Q9K_SEMA_OP_V      2U
#define Q9K_SEMA_OP_INIT   3U
#define Q9K_SEMA_OP_TRY    4U
#define Q9K_SEMA_SYNC_CODE ((uint32_t)0x204A6F6EU)

/* Portable semaphore built on Q9K_QLink (ready for ARM64 or new kernel services). */
typedef struct q9k_sema {
    uint32_t value;
    uint32_t use_count;
    uint32_t queue_length;
    Q9K_QLink waiters;
} Q9K_Sema;

/* Saturating queue-length / counter helpers (used by 68k Q9M_SemaEnqueue/Dequeue). */
Q9K_API uint32_t q9k_sema_qlen_inc(uint32_t length);
Q9K_API uint32_t q9k_sema_qlen_dec(uint32_t length);

/* Pure OS-9 semaphore state transitions (for caller-RAM records in 68k/x86). */
Q9K_API int  q9k_sema_try_acquire(uint32_t *value, uint32_t *use_count);
Q9K_API int  q9k_sema_acquire_step(uint32_t *value, uint32_t *use_count, int counting);
Q9K_API int  q9k_sema_release_step(uint32_t *value, uint32_t *use_count,
                                   int counting, int has_waiter);
Q9K_API void q9k_sema_abort_wait(uint32_t *use_count, int counting);

/* Portable Q9K_Sema operations (NULL-safe). */
Q9K_API void q9k_sema_init(Q9K_Sema *sema);
Q9K_API int  q9k_sema_try_lock(Q9K_Sema *sema);
Q9K_API int  q9k_sema_lock_or_enqueue(Q9K_Sema *sema, Q9K_QLink *waiter);
Q9K_API int  q9k_sema_unlock(Q9K_Sema *sema, Q9K_QLink **out_woken);
Q9K_API void q9k_sema_cancel_waiter(Q9K_Sema *sema, Q9K_QLink *waiter);

#ifdef Q9K_HEADER_ONLY
#include "q9k_sema.c"
#endif

#endif /* Q9K_SEMA_H */
