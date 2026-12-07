/*-------------------------------------------------------------------------------------------------
 * File:         q9k_lock.h
 *
 * Description:  Target-independent Q9-System kernel lock state machine (Q$Crlk, Q$Acqlk,
 *               Q$Caqlk, Q$Rellk, Q$Waitlk, Q$Ddlk). Provides both:
 *                 1. Pure owner-transition, waiter-priority ordering and deadlock-cycle helpers
 *                    for ABI-fixed lock records (used by kernel_x86/q9x86_lock.c).
 *                 2. A portable Q9K_QLink-backed lock (Q9K_Lock / Q9K_LockWaiter) with priority-
 *                    ordered waiter handoff, owner-checked release, unconditional handoff and
 *                    waiter cancellation (ready for ARM64 and new kernel services).
 *               Plain C89/C11, supports external and header-only linkage (see q9k_base.h).
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Initial version (22nd kernel_common component)                           | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_LOCK_H
#define Q9K_LOCK_H

#include "q9k_base.h"
#include "q9k_errno.h"
#include "q9k_sched.h"

/* Lock flags for Q9K_Lock. */
#define Q9K_LOCK_FLAG_NONE    0U /* default Q$Acqlk/Q$Caqlk rule: self-acquire succeeds */
#define Q9K_LOCK_FLAG_NO_SELF 1U /* reject self-acquire with Q9K_ERR_DEADLK */

/* Waiter node queued on a Q9K_Lock (intrusive Q9K_QLink). */
typedef struct Q9K_LockWaiter {
    Q9K_QLink link;
    uint32_t  owner_id; /* waiting process/thread ID (non-zero) */
    uint32_t  priority; /* scheduling priority (higher value runs first) */
} Q9K_LockWaiter;

/* Portable priority-ordered kernel lock built on Q9K_QLink. */
typedef struct Q9K_Lock {
    uint32_t  owner_id;     /* current owner ID, 0 = free */
    uint32_t  waiter_count; /* number of waiters currently queued */
    uint32_t  flags;        /* Q9K_LOCK_FLAG_* */
    Q9K_QLink waiters;      /* priority-ordered waiter ring (highest first, FIFO ties) */
} Q9K_Lock;

/* Lookup callback for q9k_lock_check_deadlock: write the ID that proc_id waits for into
 * *out_waits_for (0 if proc_id is not waiting) and return non-zero on valid proc_id, 0 when
 * proc_id is unknown (maps to Q9K_ERR_IPRCID). */
typedef int (*Q9K_LockWaitsForFn)(uint32_t proc_id, uint32_t *out_waits_for, void *ctx);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_try_owner
 * Description:  Pure owner-transition helper for Q$Acqlk / Q$Caqlk on an ABI-fixed lock record:
 *               claims the lock when *owner is 0, succeeds idempotently when *owner == caller_id,
 *               and returns Q9K_ERR_NOLOCK when held by another owner.
 * Parameter:    uint32_t *owner                  pointer to owner ID field (0 = free)
 *               uint32_t caller_id               requesting process ID (must be non-zero)
 * Return:       uint32_t                         Q9K_ERR_OK, Q9K_ERR_NOLOCK, or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_try_owner(uint32_t *owner, uint32_t caller_id);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_waiter_precedes
 * Description:  Ordering predicate for lock waiter queues: returns Q9K_TRUE when a waiter with
 *               new_prio should be placed ahead of an existing waiter with existing_prio (higher
 *               scheduling value first, FIFO order preserved for equal priorities).
 * Parameter:    uint32_t new_prio                priority of the incoming waiter
 *               uint32_t existing_prio           priority of the queued waiter
 * Return:       int                              Q9K_TRUE if new_prio precedes existing_prio
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_lock_waiter_precedes(uint32_t new_prio, uint32_t existing_prio);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_check_deadlock
 * Description:  Q$Ddlk cycle detector: walks the waits-for chain starting at target_id via lookup
 *               and returns Q9K_ERR_DEADLK if caller_id is reached or the chain exceeds max_steps,
 *               Q9K_ERR_IPRCID if any ID in the chain is unknown, or Q9K_ERR_OK if acyclic.
 * Parameter:    uint32_t caller_id               process about to wait
 *               uint32_t target_id               process caller_id intends to wait for (0 = clear)
 *               uint32_t max_steps               upper bound on chain hops (e.g. process capacity)
 *               Q9K_LockWaitsForFn lookup        callback resolving proc_id -> waits_for ID
 *               void *ctx                        opaque context forwarded to lookup
 * Return:       uint32_t                         Q9K_ERR_OK, Q9K_ERR_DEADLK, Q9K_ERR_IPRCID,
 *                                                or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_check_deadlock(uint32_t caller_id, uint32_t target_id,
                                         uint32_t max_steps, Q9K_LockWaitsForFn lookup,
                                         void *ctx);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_init
 * Description:  Initializes a portable Q9K_Lock as free with an empty waiter ring.
 * Parameter:    Q9K_Lock *lock                   lock to initialize
 *               uint32_t flags                   Q9K_LOCK_FLAG_*
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_init(Q9K_Lock *lock, uint32_t flags);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_waiter_init
 * Description:  Initializes a Q9K_LockWaiter node (unlinked) with owner_id and priority.
 * Parameter:    Q9K_LockWaiter *waiter           waiter node to initialize
 *               uint32_t owner_id                waiting process/thread ID
 *               uint32_t priority                scheduling priority (higher runs first)
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_waiter_init(Q9K_LockWaiter *waiter, uint32_t owner_id,
                                      uint32_t priority);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_try_acquire
 * Description:  Attempts to acquire lock without blocking (Q$Caqlk semantics). If Q9K_LOCK_FLAG_NO_SELF
 *               is set and caller already owns the lock, returns Q9K_ERR_DEADLK.
 * Parameter:    Q9K_Lock *lock                   lock
 *               uint32_t caller_id               requesting owner ID (non-zero)
 * Return:       uint32_t                         Q9K_ERR_OK, Q9K_ERR_NOLOCK, Q9K_ERR_DEADLK,
 *                                                or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_try_acquire(Q9K_Lock *lock, uint32_t caller_id);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_acquire_or_enqueue
 * Description:  Acquires lock immediately if free (or idempotently if already owned and
 *               Q9K_LOCK_FLAG_NO_SELF is clear); otherwise enqueues waiter in descending priority
 *               order (FIFO for ties) and returns Q9K_ERR_NOLOCK to signal the caller must block.
 * Parameter:    Q9K_Lock *lock                   lock
 *               Q9K_LockWaiter *waiter           waiter node (waiter->owner_id must be non-zero)
 * Return:       uint32_t                         Q9K_ERR_OK (acquired), Q9K_ERR_NOLOCK (queued),
 *                                                Q9K_ERR_DEADLK, or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_acquire_or_enqueue(Q9K_Lock *lock, Q9K_LockWaiter *waiter);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_release
 * Description:  Owner-checked release: fails with Q9K_ERR_NOLOCK when caller_id is not the current
 *               owner; otherwise hands ownership to the highest-priority waiter (written to
 *               *out_woken when non-NULL) or frees the lock.
 * Parameter:    Q9K_Lock *lock                   lock
 *               uint32_t caller_id               releasing owner ID (non-zero)
 *               Q9K_LockWaiter **out_woken       optional output receiving the woken waiter or NULL
 * Return:       uint32_t                         Q9K_ERR_OK, Q9K_ERR_NOLOCK, or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_release(Q9K_Lock *lock, uint32_t caller_id,
                                  Q9K_LockWaiter **out_woken);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_handoff
 * Description:  Unconditional handoff (Q$Rellk / Q$Waitlk semantics): transfers ownership to the
 *               highest-priority waiter (written to *out_woken when non-NULL) or sets owner to 0.
 * Parameter:    Q9K_Lock *lock                   lock
 *               Q9K_LockWaiter **out_woken       optional output receiving the woken waiter or NULL
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_handoff(Q9K_Lock *lock, Q9K_LockWaiter **out_woken);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_remove_waiter
 * Description:  Removes waiter from lock's waiter queue if present (for timeout, signal abort,
 *               or process exit cleanup). Safe no-op when waiter is not queued on lock.
 * Parameter:    Q9K_Lock *lock                   lock
 *               Q9K_LockWaiter *waiter           waiter to remove
 * Return:       int                              Q9K_TRUE if removed, Q9K_FALSE otherwise
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_lock_remove_waiter(Q9K_Lock *lock, Q9K_LockWaiter *waiter);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_is_held / q9k_lock_owner / q9k_lock_waiter_count
 * Description:  NULL-safe lock state accessors.
 * Parameter:    const Q9K_Lock *lock             lock (NULL returns Q9K_FALSE / 0)
 * Return:       int / uint32_t                   held flag, current owner ID, or waiter count
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int      q9k_lock_is_held(const Q9K_Lock *lock);
Q9K_API uint32_t q9k_lock_owner(const Q9K_Lock *lock);
Q9K_API uint32_t q9k_lock_waiter_count(const Q9K_Lock *lock);

#ifdef Q9K_HEADER_ONLY
#include "q9k_lock.c"
#endif

#endif /* Q9K_LOCK_H */
