/*
 * File:        q9x86_lock.c
 * Description: Kernel locks (system state only), as used by disk
 *              drivers and file managers. A lock has an owner process
 *              and a queue of waiters ordered by scheduling priority;
 *              waiting means sleeping inside the service until the owner
 *              hands the lock over or a signal arrives. The record and the
 *              queue have the Q9 layout, because RBF queues
 *              itself on a lock without calling the kernel.
 * Owner:       afoe
 * Version:     0.2.0
 * Date:        2026-11-15
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-15  fbl   Initial version.
 *   2    2026-11-15  fbl   Record and waiter queue in the Q9 layout:
 *                          ring of Q9 descriptors (+0x54/+0x58).
 */

#include "q9x86_lock.h"
#include "q9x86_errno.h"
#include "q9x86_osproc.h"
#include "q9x86_svcnum.h"
#include "q9x86_sysglob.h"

/*
 * Lock record (16 bytes, the lock ID is its address), Q9 layout:
 *   +0  the record's own address (validity check, 0 after Q$Dellk)
 *   +4  owner process ID, 0 = free
 *   +8  first waiter, +0xC last waiter: a ring of Q9 process
 *       descriptors linked through their fields +0x54 (next) and +0x58
 *       (previous). The record itself is the ring's head, seen as a
 *       descriptor at record - 0x4C (so that its +0x54/+0x58 are the
 *       record's +8/+0xC); an empty ring points there twice.
 * Waiters are ordered by the scheduling value (+0x20), highest first.
 * Q9 rules: an invalid ID gives 0xC6, a busy lock for
 * Q$Caqlk 0xC7, a wait ended without the lock 0xE9 (with the signal),
 * Q$Ddlk detects a cycle of waiting processes (0xFE).
 */
#define LK_SELF        0U
#define LK_OWNER       4U
#define LK_FIRST       8U
#define LK_LAST        12U
#define LK_SIZE        16U
#define LK_HEAD_BIAS   0x4CU    /* head descriptor = record - 0x4C */

#define OD_WAITS_FOR   0x48U    /* descriptor: process this one waits for */

#define KERNEL_SERVICE_TAG 0x51395356U  /* same tag as in q9x86_svc.c */

/* Lock ID from the block -> record, NULL when invalid. */
static uint8_t *lock_record(const uint8_t *block)
{
    uint8_t *lock = (uint8_t *)Q9X_PbGet32(block, Q9X_LK_ID);

    if (lock == NULL || Q9X_PbGet32(lock, LK_SELF) != (uint32_t)lock)
        return NULL;
    return lock;
}

/* Head of the waiter ring of a lock, seen as a descriptor. */
static uint8_t *ring_head(uint8_t *lock)
{
    return lock - LK_HEAD_BIAS;
}

/* Next and previous descriptor in a waiter ring. */
static uint8_t *ring_next(const uint8_t *desc)
{
    return (uint8_t *)Q9X_PbGet32(desc, Q9X_OD_LOCK_NEXT);
}

static uint8_t *ring_prev(const uint8_t *desc)
{
    return (uint8_t *)Q9X_PbGet32(desc, Q9X_OD_LOCK_PREV);
}

/* Queue a descriptor behind all waiters of equal or higher priority. */
static void enqueue(uint8_t *lock, uint8_t *desc)
{
    uint8_t *head = ring_head(lock);
    uint8_t *pos = ring_next(head);
    uint8_t *prev;

    while (pos != head && Q9X_PbGet32(desc, Q9X_OD_SCHED) <=
                          Q9X_PbGet32(pos, Q9X_OD_SCHED))
        pos = ring_next(pos);
    prev = ring_prev(pos);
    Q9X_PbPut32(desc, Q9X_OD_LOCK_PREV, (uint32_t)prev);
    Q9X_PbPut32(prev, Q9X_OD_LOCK_NEXT, (uint32_t)desc);
    Q9X_PbPut32(desc, Q9X_OD_LOCK_NEXT, (uint32_t)pos);
    Q9X_PbPut32(pos, Q9X_OD_LOCK_PREV, (uint32_t)desc);
}

/* See q9x86_lock.h: take a descriptor out of whatever ring holds it. */
void Q9X_LockDequeue(uint8_t *desc)
{
    uint8_t *next = ring_next(desc);
    uint8_t *prev = ring_prev(desc);

    if (next == NULL || prev == NULL)
        return;
    Q9X_PbPut32(prev, Q9X_OD_LOCK_NEXT, (uint32_t)next);
    Q9X_PbPut32(next, Q9X_OD_LOCK_PREV, (uint32_t)prev);
    Q9X_PbPut32(desc, Q9X_OD_LOCK_NEXT, 0U);
    Q9X_PbPut32(desc, Q9X_OD_LOCK_PREV, 0U);
}

/*
 * hand_over
 * Give the lock to its first waiter (or free it) and wake that waiter.
 *
 * Parameters:
 *   lock - lock record
 * Returns:
 *   Nothing.
 */
static void hand_over(uint8_t *lock)
{
    uint8_t *first = ring_next(ring_head(lock));
    Q9X_Process *next;
    uint32_t id;

    if (first == ring_head(lock)) {
        Q9X_PbPut32(lock, LK_OWNER, 0U);
        return;
    }
    id = Q9X_PbGet32(first, Q9X_OD_ID);
    Q9X_PbPut32(lock, LK_OWNER, id);
    Q9X_LockDequeue(first);
    next = id > 0xFFFFU ? NULL : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)id);
    if (next != NULL && next->state == Q9X_PROC_SLEEPING)
        (void)Q9X_SchedWake(&Q9X_g.sched, next);
}

/* Signal that ended a wait (0 for a kill), for the signal field. */
static uint32_t wake_signal(const Q9X_Process *p)
{
    if (p->kill_pending || p->signal_count == 0U)
        return 0U;
    return p->signals[p->signal_count - 1U];
}

/*
 * wait_for_lock
 * Queue the caller on a lock and sleep right here until it is woken;
 * then report whether it owns the lock.
 *
 * Parameters:
 *   lock  - lock record
 *   block - caller's parameter block (signal field)
 * Returns:
 *   Q9_ERR_OK (owner now), Q9_ERR_USIGP (woken without the lock) or
 *   Q9_ERR_NOLOCK when the caller cannot sleep (system process, IRQ).
 */
static uint32_t wait_for_lock(uint8_t *lock, uint8_t *block)
{
    Q9X_Process *cur = Q9X_g.sched.current;

    if (cur == Q9X_g.sched.idle || Q9X_g.irq_depth != 0U ||
        cur->os_desc == NULL)
        return Q9_ERR_NOLOCK;
    enqueue(lock, cur->os_desc);
    Q9X_SchedSleep(&Q9X_g.sched, cur, 0U);
    __asm__ volatile("int $0x81" : : : "memory");   /* Q9X_VEC_RESCHED */
    Q9X_PbPut32(block, Q9X_LK_SIGNAL, wake_signal(cur));
    if (Q9X_PbGet32(lock, LK_OWNER) == cur->id)
        return Q9_ERR_OK;
    Q9X_LockDequeue(cur->os_desc);
    return Q9_ERR_USIGP;
}

/* Q$Crlk: create a free lock with an empty waiter ring. */
static uint32_t svc_crlk(uint8_t *block, void *context)
{
    uint8_t *lock = Q9X_KAlloc(LK_SIZE);

    (void)context;
    if (lock == NULL)
        return Q9_ERR_MEMFUL;
    Q9X_PbPut32(lock, LK_SELF, (uint32_t)lock);
    Q9X_PbPut32(lock, LK_OWNER, 0U);
    Q9X_PbPut32(lock, LK_FIRST, (uint32_t)ring_head(lock));
    Q9X_PbPut32(lock, LK_LAST, (uint32_t)ring_head(lock));
    Q9X_PbPut32(block, Q9X_LK_ID, (uint32_t)lock);
    return Q9_ERR_OK;
}

/* Q$Dellk: invalidate and release a lock. */
static uint32_t svc_dellk(uint8_t *block, void *context)
{
    uint8_t *lock = lock_record(block);

    (void)context;
    if (lock == NULL)
        return Q9_ERR_LOCKID;
    Q9X_PbPut32(lock, LK_SELF, 0U);
    return Q9X_ArenaFree(&Q9X_g.arena, lock, LK_SIZE);
}

/* Q$Acqlk: take the lock, waiting while another process owns it. */
static uint32_t svc_acqlk(uint8_t *block, void *context)
{
    uint8_t *lock = lock_record(block);
    uint32_t owner;

    (void)context;
    if (lock == NULL)
        return Q9_ERR_LOCKID;
    Q9X_PbPut32(block, Q9X_LK_SIGNAL, 0U);
    owner = Q9X_PbGet32(lock, LK_OWNER);
    if (owner == 0U) {
        Q9X_PbPut32(lock, LK_OWNER, Q9X_g.sched.current->id);
        return Q9_ERR_OK;
    }
    if (owner == Q9X_g.sched.current->id)
        return Q9_ERR_OK;
    return wait_for_lock(lock, block);
}

/* Q$Caqlk: take the lock only when that needs no waiting. */
static uint32_t svc_caqlk(uint8_t *block, void *context)
{
    uint8_t *lock = lock_record(block);
    uint32_t owner;

    (void)context;
    if (lock == NULL)
        return Q9_ERR_LOCKID;
    owner = Q9X_PbGet32(lock, LK_OWNER);
    if (owner == 0U)
        Q9X_PbPut32(lock, LK_OWNER, Q9X_g.sched.current->id);
    else if (owner != Q9X_g.sched.current->id)
        return Q9_ERR_NOLOCK;
    return Q9_ERR_OK;
}

/* Q$Rellk: pass the lock to the first waiter (or free it). The caller
 * need not be the owner. */
static uint32_t svc_rellk(uint8_t *block, void *context)
{
    uint8_t *lock = lock_record(block);

    (void)context;
    if (lock == NULL)
        return Q9_ERR_LOCKID;
    hand_over(lock);
    return Q9_ERR_OK;
}

/* Q$Waitlk: pass the lock on and wait until it comes back. When nobody
 * waited, the lock is free and the caller gets it after the next
 * process that takes it releases it. */
static uint32_t svc_waitlk(uint8_t *block, void *context)
{
    uint8_t *lock = lock_record(block);

    (void)context;
    if (lock == NULL)
        return Q9_ERR_LOCKID;
    Q9X_PbPut32(block, Q9X_LK_SIGNAL, 0U);
    hand_over(lock);
    return wait_for_lock(lock, block);
}

/*
 * svc_ddlk
 * Q$Ddlk: record which process the caller is about to wait for, unless
 * that would close a cycle of waiting processes.
 *
 * Parameters:
 *   block   - parameter block (Q9X_LK_PROCID, 0 = clear)
 *   context - unused
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_DEADLK or Q9_ERR_IPRCID.
 */
static uint32_t svc_ddlk(uint8_t *block, void *context)
{
    uint32_t target = Q9X_PbGet32(block, Q9X_LK_PROCID);
    uint8_t *own = Q9X_g.sched.current->os_desc;
    uint32_t id = target;
    uint32_t steps = 0U;

    (void)context;
    if (own == NULL)
        return Q9_ERR_IPRCID;
    while (id != 0U) {
        const Q9X_Process *p = id > 0xFFFFU ? NULL
            : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)id);

        if (p == NULL || p->os_desc == NULL)
            return Q9_ERR_IPRCID;
        id = Q9X_PbGet32(p->os_desc, OD_WAITS_FOR);
        if (id == Q9X_g.sched.current->id || ++steps > Q9X_g.procs.capacity)
            return Q9_ERR_DEADLK;
    }
    Q9X_PbPut32(own, OD_WAITS_FOR, target);
    return Q9_ERR_OK;
}

/* Enter one lock service in the system-state table. */
static void install(uint32_t code, Q9X_SvcHandler handler)
{
    (void)Q9X_SvcSet(&Q9X_g.svc, Q9X_SVC_SYSTEM, code, (uint32_t)handler,
                     0U, KERNEL_SERVICE_TAG, Q9X_SVC_EDITION,
                     Q9X_SVC_EDITION);
}

/* See q9x86_lock.h. */
void Q9X_LockInstall(void)
{
    install(Q9_SVC_CRLK, svc_crlk);
    install(Q9_SVC_ACQLK, svc_acqlk);
    install(Q9_SVC_CAQLK, svc_caqlk);
    install(Q9_SVC_RELLK, svc_rellk);
    install(Q9_SVC_DELLK, svc_dellk);
    install(Q9_SVC_DDLK, svc_ddlk);
    install(Q9_SVC_WAITLK, svc_waitlk);
}
