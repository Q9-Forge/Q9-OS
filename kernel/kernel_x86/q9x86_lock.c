//-------------------------------------------------------------------------------------------------
// File:         q9x86_lock.c
//
// Description:  Kernel locks (system state only), as used by disk drivers and file managers. A
//               lock has an owner process and a queue of waiters ordered by scheduling priority;
//               waiting means sleeping inside the service until the owner hands the lock over or a
//               signal arrives. The record and the queue have the Q9 layout, because RBF queues
//               itself on a lock without calling the kernel.
// Owner:        cla / afoe
// Version:      0.13
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Named constants instead of numbers                                       | cla
// 26-11-25| 0.12| Comments: error names instead of numbers, named offsets, wording         | cla
// 26-12-07| 0.13| Delegate owner transitions, waiter priority and Q$Ddlk to q9k_lock       | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "../kernel_common/q9k_lock.h"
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
 *       descriptors linked through their fields Q9X_OD_LOCK_NEXT and Q9X_OD_LOCK_PREV
 *       (previous). The record itself is the ring's head, seen as a
 *       descriptor at record - 0x4C (so that its Q9X_OD_LOCK_NEXT/PREV are the
 *       record's +8/+0xC); an empty ring points there twice.
 * Waiters are ordered by the scheduling value (Q9X_OD_SCHED), highest first.
 * Q9 rules: an invalid ID gives Q9_ERR_LOCKID, a busy lock for
 * Q$Caqlk Q9_ERR_NOLOCK, a wait ended without the lock Q9_ERR_USIGP (with the signal),
 * Q$Ddlk detects a cycle of waiting processes (Q9_ERR_DEADLK).
 */
#define LK_SELF        0U
#define LK_OWNER       4U
#define LK_FIRST       8U
#define LK_LAST        12U
#define LK_SIZE        16U
#define LK_HEAD_BIAS   0x4CU    /* head descriptor = record - 0x4C */

#define OD_WAITS_FOR   0x48U    /* descriptor: process this one waits for */

#define KERNEL_SERVICE_TAG 0x51395356U  /* same tag as in q9x86_svc.c */

//-------------------------------------------------------------------------------------------------
// Function:     lock_record
// Description:  Lock ID from the block -> record, NULL when invalid.
// Parameter:    const uint8_t *block             parameter block of the call
// Return:       uint8_t *                        lock record or NULL
//-------------------------------------------------------------------------------------------------
static uint8_t *lock_record(const uint8_t *block)
{
    uint8_t *lock = (uint8_t *)Q9X_PbGet32(block, Q9X_LK_ID);

    if (lock == NULL || Q9X_PbGet32(lock, LK_SELF) != (uint32_t)lock)
        return NULL;
    return lock;
}

//-------------------------------------------------------------------------------------------------
// Function:     ring_head
// Description:  Head of the waiter ring of a lock, seen as a descriptor.
// Parameter:    uint8_t *lock                    lock record
// Return:       uint8_t *                        head of the ring
//-------------------------------------------------------------------------------------------------
static uint8_t *ring_head(uint8_t *lock)
{
    return lock - LK_HEAD_BIAS;
}

//-------------------------------------------------------------------------------------------------
// Function:     ring_next
// Description:  Next descriptor in a waiter ring.
// Parameter:    const uint8_t *desc              process descriptor
// Return:       uint8_t *                        next descriptor
//-------------------------------------------------------------------------------------------------
static uint8_t *ring_next(const uint8_t *desc)
{
    return (uint8_t *)Q9X_PbGet32(desc, Q9X_OD_LOCK_NEXT);
}

//-------------------------------------------------------------------------------------------------
// Function:     ring_prev
// Description:  Previous descriptor in a waiter ring.
// Parameter:    const uint8_t *desc              process descriptor
// Return:       uint8_t *                        previous descriptor
//-------------------------------------------------------------------------------------------------
static uint8_t *ring_prev(const uint8_t *desc)
{
    return (uint8_t *)Q9X_PbGet32(desc, Q9X_OD_LOCK_PREV);
}

//-------------------------------------------------------------------------------------------------
// Function:     enqueue
// Description:  Queue a descriptor behind all waiters of equal or higher priority.
// Parameter:    uint8_t *lock                    lock record
//               uint8_t *desc                    process descriptor
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void enqueue(uint8_t *lock, uint8_t *desc)
{
    uint8_t *head = ring_head(lock);
    uint8_t *pos = ring_next(head);
    uint8_t *prev;

    while (pos != head &&
           !q9k_lock_waiter_precedes(Q9X_PbGet32(desc, Q9X_OD_SCHED),
                                     Q9X_PbGet32(pos, Q9X_OD_SCHED)))
        pos = ring_next(pos);
    prev = ring_prev(pos);
    Q9X_PbPut32(desc, Q9X_OD_LOCK_PREV, (uint32_t)prev);
    Q9X_PbPut32(prev, Q9X_OD_LOCK_NEXT, (uint32_t)desc);
    Q9X_PbPut32(desc, Q9X_OD_LOCK_NEXT, (uint32_t)pos);
    Q9X_PbPut32(pos, Q9X_OD_LOCK_PREV, (uint32_t)desc);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_LockDequeue
// Description:  See q9x86_lock.h: take a descriptor out of whatever ring holds it.
// Parameter:    uint8_t *desc                    process descriptor
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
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

//-------------------------------------------------------------------------------------------------
// Function:     hand_over
// Description:  Give the lock to its first waiter (or free it) and wake that waiter.
// Parameter:    uint8_t *lock                    lock record
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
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
    next = id > Q9X_PID_MAX ? NULL : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)id);
    if (next != NULL && next->state == Q9X_PROC_SLEEPING)
        (void)Q9X_SchedWake(&Q9X_g.sched, next);
}

//-------------------------------------------------------------------------------------------------
// Function:     wake_signal
// Description:  Signal that ended a wait (0 for a kill), for the signal field.
// Parameter:    const Q9X_Process *p             process
// Return:       uint32_t                         signal code, 0 for a kill
//-------------------------------------------------------------------------------------------------
static uint32_t wake_signal(const Q9X_Process *p)
{
    if (p->kill_pending || p->signal_count == 0U)
        return 0U;
    return p->signals[p->signal_count - 1U];
}

//-------------------------------------------------------------------------------------------------
// Function:     wait_for_lock
// Description:  Queue the caller on a lock and sleep right here until it is woken; then report
//               whether it owns the lock.
// Parameter:    uint8_t *lock                    lock record
//               uint8_t *block                   caller's parameter block (signal field)
// Return:       uint32_t                         Q9_ERR_OK (owner now), Q9_ERR_USIGP (woken
//                                                without the lock) or Q9_ERR_NOLOCK when the
//                                                caller cannot sleep (system process, IRQ).
//-------------------------------------------------------------------------------------------------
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

//-------------------------------------------------------------------------------------------------
// Function:     svc_crlk
// Description:  Q$Crlk: create a free lock with an empty waiter ring.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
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

//-------------------------------------------------------------------------------------------------
// Function:     svc_dellk
// Description:  Q$Dellk: invalidate and release a lock.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_dellk(uint8_t *block, void *context)
{
    uint8_t *lock = lock_record(block);

    (void)context;
    if (lock == NULL)
        return Q9_ERR_LOCKID;
    Q9X_PbPut32(lock, LK_SELF, 0U);
    return Q9X_ArenaFree(&Q9X_g.arena, lock, LK_SIZE);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_acqlk
// Description:  Q$Acqlk: take the lock, waiting while another process owns it.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_acqlk(uint8_t *block, void *context)
{
    uint8_t *lock = lock_record(block);
    uint32_t owner;

    (void)context;
    if (lock == NULL)
        return Q9_ERR_LOCKID;
    Q9X_PbPut32(block, Q9X_LK_SIGNAL, 0U);
    owner = Q9X_PbGet32(lock, LK_OWNER);
    if (q9k_lock_try_owner(&owner, Q9X_g.sched.current->id) == Q9_ERR_OK) {
        Q9X_PbPut32(lock, LK_OWNER, owner);
        return Q9_ERR_OK;
    }
    return wait_for_lock(lock, block);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_caqlk
// Description:  Q$Caqlk: take the lock only when that needs no waiting.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_caqlk(uint8_t *block, void *context)
{
    uint8_t *lock = lock_record(block);
    uint32_t owner;

    (void)context;
    if (lock == NULL)
        return Q9_ERR_LOCKID;
    owner = Q9X_PbGet32(lock, LK_OWNER);
    if (q9k_lock_try_owner(&owner, Q9X_g.sched.current->id) != Q9_ERR_OK)
        return Q9_ERR_NOLOCK;
    Q9X_PbPut32(lock, LK_OWNER, owner);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_rellk
// Description:  Q$Rellk: pass the lock to the first waiter (or free it). The caller need not be
//               the owner.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_rellk(uint8_t *block, void *context)
{
    uint8_t *lock = lock_record(block);

    (void)context;
    if (lock == NULL)
        return Q9_ERR_LOCKID;
    hand_over(lock);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_waitlk
// Description:  Q$Waitlk: pass the lock on and wait until it comes back. When nobody waited, the
//               lock is free and the caller gets it after the next process that takes it releases
//               it.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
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

//-------------------------------------------------------------------------------------------------
// Function:     ddlk_lookup_waits_for
// Description:  Q9K_LockWaitsForFn callback for q9k_lock_check_deadlock: resolves proc_id to its
//               OD_WAITS_FOR field in the x86 process table.
// Parameter:    uint32_t proc_id                 process ID to inspect
//               uint32_t *out_waits_for          output receiving the target ID (0 if none)
//               void *ctx                        unused
// Return:       int                              1 when proc_id is valid, 0 otherwise
//-------------------------------------------------------------------------------------------------
static int ddlk_lookup_waits_for(uint32_t proc_id, uint32_t *out_waits_for, void *ctx)
{
    const Q9X_Process *p = proc_id > Q9X_PID_MAX ? NULL
        : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)proc_id);

    (void)ctx;
    if (p == NULL || p->os_desc == NULL)
        return 0;
    *out_waits_for = Q9X_PbGet32(p->os_desc, OD_WAITS_FOR);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_ddlk
// Description:  Q$Ddlk: record which process the caller is about to wait for, unless that would
//               close a cycle of waiting processes.
// Parameter:    uint8_t *block                   parameter block (Q9X_LK_PROCID, 0 = clear)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_DEADLK or Q9_ERR_IPRCID.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_ddlk(uint8_t *block, void *context)
{
    uint32_t target = Q9X_PbGet32(block, Q9X_LK_PROCID);
    uint8_t *own = Q9X_g.sched.current->os_desc;
    uint32_t rc;

    (void)context;
    if (own == NULL)
        return Q9_ERR_IPRCID;
    rc = q9k_lock_check_deadlock(Q9X_g.sched.current->id, target,
                                 Q9X_g.procs.capacity, ddlk_lookup_waits_for,
                                 NULL);
    if (rc != Q9_ERR_OK)
        return rc;
    Q9X_PbPut32(own, OD_WAITS_FOR, target);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     install
// Description:  Enter one lock service in the system-state table.
// Parameter:    uint32_t code                    service code
//               Q9X_SvcHandler handler           handler routine
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void install(uint32_t code, Q9X_SvcHandler handler)
{
    (void)Q9X_SvcSet(&Q9X_g.svc, Q9X_SVC_SYSTEM, code, (uint32_t)handler,
                     0U, KERNEL_SERVICE_TAG, Q9X_SVC_EDITION,
                     Q9X_SVC_EDITION);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_LockInstall
// Description:  Install the lock services in the system-state table.
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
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
