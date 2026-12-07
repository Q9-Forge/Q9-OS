/*-------------------------------------------------------------------------------------------------
 * File:         q9k_lock.c
 *
 * Description:  Implementation of the target-independent Q9-System kernel lock state machine
 *               and deadlock detector declared in q9k_lock.h. Compiled either as its own
 *               translation unit (external linkage) or included by q9k_lock.h under
 *               Q9K_HEADER_ONLY.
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

#ifndef Q9K_HEADER_ONLY
#include "q9k_lock.h"
#endif

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_waiter_from_link
 * Description:  Recovers the enclosing Q9K_LockWaiter pointer from its embedded Q9K_QLink.
 * Parameter:    Q9K_QLink *link                  link pointer (first member of Q9K_LockWaiter)
 * Return:       Q9K_LockWaiter *                 enclosing waiter pointer
 *-------------------------------------------------------------------------------------------------*/
Q9K_PRIVATE Q9K_LockWaiter *q9k_lock_waiter_from_link(Q9K_QLink *link)
{
    return (Q9K_LockWaiter *)(void *)link;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_try_owner
 * Description:  Pure owner-transition helper for Q$Acqlk / Q$Caqlk on an ABI-fixed lock record:
 *               claims the lock when *owner is 0, succeeds idempotently when *owner == caller_id,
 *               and returns Q9K_ERR_NOLOCK when held by another owner.
 * Parameter:    uint32_t *owner                  pointer to owner ID field (0 = free)
 *               uint32_t caller_id               requesting process ID (must be non-zero)
 * Return:       uint32_t                         Q9K_ERR_OK, Q9K_ERR_NOLOCK, or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_try_owner(uint32_t *owner, uint32_t caller_id)
{
    if (owner == NULL || caller_id == 0U) {
        return Q9K_ERR_PARAM;
    }
    if (*owner == 0U) {
        *owner = caller_id;
        return Q9K_ERR_OK;
    }
    if (*owner == caller_id) {
        return Q9K_ERR_OK;
    }
    return Q9K_ERR_NOLOCK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_waiter_precedes
 * Description:  Ordering predicate for lock waiter queues: returns Q9K_TRUE when a waiter with
 *               new_prio should be placed ahead of an existing waiter with existing_prio (higher
 *               scheduling value first, FIFO order preserved for equal priorities).
 * Parameter:    uint32_t new_prio                priority of the incoming waiter
 *               uint32_t existing_prio           priority of the queued waiter
 * Return:       int                              Q9K_TRUE if new_prio precedes existing_prio
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_lock_waiter_precedes(uint32_t new_prio, uint32_t existing_prio)
{
    return new_prio > existing_prio ? Q9K_TRUE : Q9K_FALSE;
}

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
                                         void *ctx)
{
    uint32_t id = target_id;
    uint32_t steps = 0U;

    if (target_id == 0U) {
        return Q9K_ERR_OK;
    }
    if (caller_id == 0U || lookup == NULL) {
        return Q9K_ERR_PARAM;
    }
    while (id != 0U) {
        uint32_t next_id = 0U;

        if (!lookup(id, &next_id, ctx)) {
            return Q9K_ERR_IPRCID;
        }
        id = next_id;
        steps += 1U;
        if (id == caller_id || steps > max_steps) {
            return Q9K_ERR_DEADLK;
        }
    }
    return Q9K_ERR_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_init
 * Description:  Initializes a portable Q9K_Lock as free with an empty waiter ring.
 * Parameter:    Q9K_Lock *lock                   lock to initialize
 *               uint32_t flags                   Q9K_LOCK_FLAG_*
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_init(Q9K_Lock *lock, uint32_t flags)
{
    if (lock == NULL) {
        return Q9K_ERR_PARAM;
    }
    lock->owner_id = 0U;
    lock->waiter_count = 0U;
    lock->flags = flags;
    q9k_qlink_init(&lock->waiters);
    return Q9K_ERR_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_waiter_init
 * Description:  Initializes a Q9K_LockWaiter node (unlinked) with owner_id and priority.
 * Parameter:    Q9K_LockWaiter *waiter           waiter node to initialize
 *               uint32_t owner_id                waiting process/thread ID
 *               uint32_t priority                scheduling priority (higher runs first)
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_waiter_init(Q9K_LockWaiter *waiter, uint32_t owner_id,
                                      uint32_t priority)
{
    if (waiter == NULL || owner_id == 0U) {
        return Q9K_ERR_PARAM;
    }
    waiter->link.next = NULL;
    waiter->link.prev = NULL;
    waiter->owner_id = owner_id;
    waiter->priority = priority;
    return Q9K_ERR_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_try_acquire
 * Description:  Attempts to acquire lock without blocking (Q$Caqlk semantics). If
 *               Q9K_LOCK_FLAG_NO_SELF is set and caller already owns the lock, returns
 *               Q9K_ERR_DEADLK.
 * Parameter:    Q9K_Lock *lock                   lock
 *               uint32_t caller_id               requesting owner ID (non-zero)
 * Return:       uint32_t                         Q9K_ERR_OK, Q9K_ERR_NOLOCK, Q9K_ERR_DEADLK,
 *                                                or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_try_acquire(Q9K_Lock *lock, uint32_t caller_id)
{
    if (lock == NULL || caller_id == 0U) {
        return Q9K_ERR_PARAM;
    }
    if (lock->owner_id == caller_id && (lock->flags & Q9K_LOCK_FLAG_NO_SELF) != 0U) {
        return Q9K_ERR_DEADLK;
    }
    return q9k_lock_try_owner(&lock->owner_id, caller_id);
}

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
Q9K_API uint32_t q9k_lock_acquire_or_enqueue(Q9K_Lock *lock, Q9K_LockWaiter *waiter)
{
    uint32_t rc;
    Q9K_QLink *pos;

    if (lock == NULL || waiter == NULL || waiter->owner_id == 0U) {
        return Q9K_ERR_PARAM;
    }
    rc = q9k_lock_try_acquire(lock, waiter->owner_id);
    if (rc != Q9K_ERR_NOLOCK) {
        return rc;
    }

    pos = lock->waiters.next;
    while (pos != &lock->waiters) {
        Q9K_LockWaiter *cur = q9k_lock_waiter_from_link(pos);

        if (q9k_lock_waiter_precedes(waiter->priority, cur->priority)) {
            break;
        }
        pos = pos->next;
    }
    q9k_qlink_insert_before(pos, &waiter->link);
    lock->waiter_count += 1U;
    return Q9K_ERR_NOLOCK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_handoff
 * Description:  Unconditional handoff (Q$Rellk / Q$Waitlk semantics): transfers ownership to the
 *               highest-priority waiter (written to *out_woken when non-NULL) or sets owner to 0.
 * Parameter:    Q9K_Lock *lock                   lock
 *               Q9K_LockWaiter **out_woken       optional output receiving the woken waiter or NULL
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_handoff(Q9K_Lock *lock, Q9K_LockWaiter **out_woken)
{
    Q9K_QLink *first;
    Q9K_LockWaiter *next;

    if (out_woken != NULL) {
        *out_woken = NULL;
    }
    if (lock == NULL) {
        return Q9K_ERR_PARAM;
    }
    if (q9k_qlink_empty(&lock->waiters)) {
        lock->owner_id = 0U;
        return Q9K_ERR_OK;
    }
    first = lock->waiters.next;
    q9k_qlink_remove(first);
    if (lock->waiter_count > 0U) {
        lock->waiter_count -= 1U;
    }
    next = q9k_lock_waiter_from_link(first);
    lock->owner_id = next->owner_id;
    if (out_woken != NULL) {
        *out_woken = next;
    }
    return Q9K_ERR_OK;
}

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
                                  Q9K_LockWaiter **out_woken)
{
    if (out_woken != NULL) {
        *out_woken = NULL;
    }
    if (lock == NULL || caller_id == 0U) {
        return Q9K_ERR_PARAM;
    }
    if (lock->owner_id == 0U || lock->owner_id != caller_id) {
        return Q9K_ERR_NOLOCK;
    }
    return q9k_lock_handoff(lock, out_woken);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_remove_waiter
 * Description:  Removes waiter from lock's waiter queue if present (for timeout, signal abort,
 *               or process exit cleanup). Safe no-op when waiter is not queued on lock.
 * Parameter:    Q9K_Lock *lock                   lock
 *               Q9K_LockWaiter *waiter           waiter to remove
 * Return:       int                              Q9K_TRUE if removed, Q9K_FALSE otherwise
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_lock_remove_waiter(Q9K_Lock *lock, Q9K_LockWaiter *waiter)
{
    Q9K_QLink *pos;

    if (lock == NULL || waiter == NULL) {
        return Q9K_FALSE;
    }
    for (pos = lock->waiters.next; pos != &lock->waiters; pos = pos->next) {
        if (pos == &waiter->link) {
            q9k_qlink_remove(pos);
            if (lock->waiter_count > 0U) {
                lock->waiter_count -= 1U;
            }
            return Q9K_TRUE;
        }
    }
    return Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_is_held
 * Description:  Returns Q9K_TRUE when lock is currently held by an owner, Q9K_FALSE otherwise.
 * Parameter:    const Q9K_Lock *lock             lock (NULL returns Q9K_FALSE)
 * Return:       int                              Q9K_TRUE or Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_lock_is_held(const Q9K_Lock *lock)
{
    if (lock == NULL) {
        return Q9K_FALSE;
    }
    return lock->owner_id != 0U ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_owner
 * Description:  Returns the current owner ID of lock, or 0 when free or NULL.
 * Parameter:    const Q9K_Lock *lock             lock
 * Return:       uint32_t                         owner ID or 0
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_owner(const Q9K_Lock *lock)
{
    if (lock == NULL) {
        return 0U;
    }
    return lock->owner_id;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_lock_waiter_count
 * Description:  Returns the number of waiters currently queued on lock, or 0 when NULL.
 * Parameter:    const Q9K_Lock *lock             lock
 * Return:       uint32_t                         queued waiter count
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_lock_waiter_count(const Q9K_Lock *lock)
{
    if (lock == NULL) {
        return 0U;
    }
    return lock->waiter_count;
}
