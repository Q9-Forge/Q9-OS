//-------------------------------------------------------------------------------------------------
// File:         q9x86_sema.c
//
// Description:  Semaphores (Q$Sema) with the record layout and the rules of the Q9 interface. User
//               code takes a free semaphore itself and calls the kernel only to wait (P) or to
//               wake the next waiter (V); with the counting flag the kernel keeps value and use
//               count itself.
// Owner:        cla / afoe
// Version:      0.12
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
// 26-12-06| 0.13| Delegate semaphore count/state transitions to kernel_common/q9k_sema     | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_sema.h"
#include "q9x86_errno.h"
#include "q9x86_osproc.h"
#include "q9x86_svcnum.h"
#include "q9x86_sysglob.h"
#include "../kernel_common/q9k_sema.h"

/*
 * Semaphore record (0x30 bytes, in the caller's memory):
 *   +0x00 value (0 = free), +0x04 use count, +0x08 first and +0x0C last
 *   waiter, +0x10 queue length, +0x14 owner, +0x18 user field,
 *   +0x1C flags, +0x20 sync code, +0x24 reserved.
 * The waiters form a ring of Q9 descriptors linked through their
 * fields Q9X_OD_QUEUE_NEXT and Q9X_OD_QUEUE_PREV; the record is the ring's
 * head, seen as a descriptor at record - 0x44. A record that never had
 * a waiter holds 0 in both links.
 */
#define SEM_VALUE      0x00U
#define SEM_COUNT      0x04U
#define SEM_FIRST      0x08U
#define SEM_LAST       0x0CU
#define SEM_FLAGS      0x1CU
#define SEM_SYNC       0x20U
#define SEM_SIZE       0x30U
#define SEM_HEAD_BIAS  0x44U

#define SEM_SYNC_CODE  0x204A6F6EU  /* sync code of a valid record */
#define SEM_F_COUNTING 0x02U        /* kernel keeps value and use count */
#define SEM_F_INIT     0x08U        /* flags after initialisation */

#define SEM_OP_P       1U           /* wait until free */
#define SEM_OP_V       2U           /* release, wake the first waiter */
#define SEM_OP_INIT    3U           /* (re)initialise the record */
#define SEM_OP_TRY     4U           /* take without waiting (counting) */

/* Results of the Q9 interface. */
#define SEM_E_BADREC   0xABU        /* record not valid */
#define SEM_E_WAITING  0xB1U        /* stays in the block of a waiter that
                                       no V released (signal) */
#define SEM_E_BUSY     0x00070001U  /* SEM_OP_TRY on a taken semaphore */

#define QUEUE_CHAR     0x70U        /* 'p': waiting in a semaphore queue */
#define KERNEL_SERVICE_TAG 0x51395356U  /* same tag as in q9x86_svc.c */

//-------------------------------------------------------------------------------------------------
// Function:     ring_head
// Description:  Head of the waiter ring, seen as a descriptor.
// Parameter:    uint8_t *sem                     semaphore record
// Return:       uint8_t *                        head of the ring
//-------------------------------------------------------------------------------------------------
static uint8_t *ring_head(uint8_t *sem)
{
    return sem - SEM_HEAD_BIAS;
}

//-------------------------------------------------------------------------------------------------
// Function:     dequeue
// Description:  Take a descriptor out of the waiter ring it is in (if any).
// Parameter:    uint8_t *desc                    process descriptor
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void dequeue(uint8_t *desc)
{
    uint8_t *next = (uint8_t *)Q9X_PbGet32(desc, Q9X_OD_QUEUE_NEXT);
    uint8_t *prev = (uint8_t *)Q9X_PbGet32(desc, Q9X_OD_QUEUE_PREV);

    if (next == NULL || prev == NULL)
        return;
    Q9X_PbPut32(prev, Q9X_OD_QUEUE_NEXT, (uint32_t)next);
    Q9X_PbPut32(next, Q9X_OD_QUEUE_PREV, (uint32_t)prev);
    Q9X_PbPut32(desc, Q9X_OD_QUEUE_NEXT, 0U);
    Q9X_PbPut32(desc, Q9X_OD_QUEUE_PREV, 0U);
}

//-------------------------------------------------------------------------------------------------
// Function:     op_p
// Description:  P operation: return at once when the semaphore is free, otherwise queue the caller
//               at the end of the ring and let it sleep. The result arrives in its block: V writes
//               0; a signal leaves SEM_E_WAITING.
// Parameter:    uint8_t *sem                     semaphore record
//               uint8_t *block                   caller's parameter block
// Return:       uint32_t                         Q9_ERR_OK, Q9X_SVC_NO_STATUS (caller sleeps) or
//                                                Q9_ERR_NOLOCK when the caller cannot sleep.
//-------------------------------------------------------------------------------------------------
static uint32_t op_p(uint8_t *sem, uint8_t *block)
{
    Q9X_Process *cur = Q9X_g.sched.current;
    uint8_t *head = ring_head(sem);
    uint8_t *last;

    int counting = (Q9X_PbGet32(sem, SEM_FLAGS) & SEM_F_COUNTING) != 0U;
    uint32_t value = Q9X_PbGet32(sem, SEM_VALUE);
    uint32_t count = Q9X_PbGet32(sem, SEM_COUNT);
    int acquired = q9k_sema_acquire_step(&value, &count, counting);

    Q9X_PbPut32(sem, SEM_VALUE, value);
    Q9X_PbPut32(sem, SEM_COUNT, count);
    if (acquired)
        return Q9_ERR_OK;
    if (cur == Q9X_g.sched.idle || Q9X_g.irq_depth != 0U ||
        cur->os_desc == NULL)
        return Q9_ERR_NOLOCK;
    if (Q9X_PbGet32(sem, SEM_FIRST) == 0U) {
        Q9X_PbPut32(sem, SEM_FIRST, (uint32_t)head);
        Q9X_PbPut32(sem, SEM_LAST, (uint32_t)head);
    }
    last = (uint8_t *)Q9X_PbGet32(sem, SEM_LAST);
    Q9X_PbPut32(cur->os_desc, Q9X_OD_QUEUE_PREV, (uint32_t)last);
    Q9X_PbPut32(cur->os_desc, Q9X_OD_QUEUE_NEXT, (uint32_t)head);
    Q9X_PbPut32(last, Q9X_OD_QUEUE_NEXT, (uint32_t)cur->os_desc);
    Q9X_PbPut32(sem, SEM_LAST, (uint32_t)cur->os_desc);
    Q9X_PbPut32(cur->os_desc, Q9X_OD_QUEUE, QUEUE_CHAR);
    Q9X_PbPut32(block, Q9X_PB_ERROR, SEM_E_WAITING);
    Q9X_SchedSleep(&Q9X_g.sched, cur, 0U);
    return Q9X_SVC_NO_STATUS;
}

//-------------------------------------------------------------------------------------------------
// Function:     op_v
// Description:  V operation: release the semaphore (counting mode) and wake the first waiter,
//               which then owns it.
// Parameter:    uint8_t *sem                     semaphore record
// Return:       uint32_t                         Q9_ERR_OK, or Q9_ERR_PARAM when the use count
//                                                would go below 0.
//-------------------------------------------------------------------------------------------------
static uint32_t op_v(uint8_t *sem)
{
    int counting = (Q9X_PbGet32(sem, SEM_FLAGS) & SEM_F_COUNTING) != 0U;
    uint8_t *first = (uint8_t *)Q9X_PbGet32(sem, SEM_FIRST);
    int has_waiter = (first != NULL && first != ring_head(sem));
    uint32_t value = Q9X_PbGet32(sem, SEM_VALUE);
    uint32_t count = Q9X_PbGet32(sem, SEM_COUNT);
    uint32_t error = q9k_sema_release_step(&value, &count, counting, has_waiter)
        ? Q9_ERR_OK : Q9_ERR_PARAM;

    Q9X_PbPut32(sem, SEM_VALUE, value);
    Q9X_PbPut32(sem, SEM_COUNT, count);
    if (has_waiter) {
        uint32_t id = Q9X_PbGet32(first, Q9X_OD_ID);
        Q9X_Process *p = id > Q9X_PID_MAX ? NULL
            : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)id);

        dequeue(first);
        if (p != NULL) {
            if (p->sema_block != NULL)
                Q9X_PbPut32(p->sema_block, Q9X_PB_ERROR, Q9_ERR_OK);
            p->sema_block = NULL;
            if (p->state == Q9X_PROC_SLEEPING)
                (void)Q9X_SchedWake(&Q9X_g.sched, p);
        }
    }
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_sema
// Description:  Q$Sema: operation in the block on the semaphore record in the block.
// Parameter:    uint8_t *block                   parameter block (Q9X_SEMA_*)
//               void *context                    unused
// Return:       uint32_t                         Operation result (see the operations),
//                                                Q9_ERR_PARAM for an unknown operation or an odd
//                                                record address, SEM_E_BADREC for a record that
//                                                was not initialised.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_sema(uint8_t *block, void *context)
{
    uint8_t *sem = (uint8_t *)Q9X_PbGet32(block, Q9X_SEMA_ADDR);
    uint32_t op = Q9X_PbGet32(block, Q9X_SEMA_OP);
    uint32_t i;

    (void)context;
    if (op == SEM_OP_INIT) {
        if (((uint32_t)sem & 1U) != 0U)
            return Q9_ERR_PARAM;
        if (Q9X_PbGet32(sem, SEM_SYNC) != SEM_SYNC_CODE ||
            (Q9X_PbGet32(sem, SEM_FLAGS) & SEM_F_INIT) == 0U) {
            for (i = 0U; i < SEM_SIZE; i += 4U)
                Q9X_PbPut32(sem, i, 0U);
            Q9X_PbPut32(sem, SEM_FLAGS, SEM_F_INIT);
            Q9X_PbPut32(sem, SEM_SYNC, SEM_SYNC_CODE);
        }
        return Q9_ERR_OK;
    }
    if (((Q9X_PbGet32(sem, SEM_FIRST) | Q9X_PbGet32(sem, SEM_LAST)) & 1U)
            != 0U || Q9X_PbGet32(sem, SEM_SYNC) != SEM_SYNC_CODE)
        return SEM_E_BADREC;
    switch (op) {
    case SEM_OP_P: {
        uint32_t error;

        Q9X_g.sched.current->sema_block = block;
        error = op_p(sem, block);
        if (error != Q9X_SVC_NO_STATUS)
            Q9X_g.sched.current->sema_block = NULL;
        return error;
    }
    case SEM_OP_V:
        return op_v(sem);
    case SEM_OP_TRY: {
        uint32_t value;
        uint32_t count;

        if ((Q9X_PbGet32(sem, SEM_FLAGS) & SEM_F_COUNTING) == 0U)
            return Q9_ERR_UNKSVC;
        value = Q9X_PbGet32(sem, SEM_VALUE);
        count = Q9X_PbGet32(sem, SEM_COUNT);
        if (!q9k_sema_try_acquire(&value, &count))
            return SEM_E_BUSY;
        Q9X_PbPut32(sem, SEM_VALUE, value);
        Q9X_PbPut32(sem, SEM_COUNT, count);
        return Q9_ERR_OK;
    }
    default:
        return Q9_ERR_PARAM;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SemaAbort
// Description:  End the semaphore wait of a process (signal, kill or end): out of the queue, use
//               count back; its block keeps the "no V" result. Nothing when it does not wait.
// Parameter:    Q9X_Process *process             process
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_SemaAbort(Q9X_Process *process)
{
    uint8_t *sem;

    if (process->sema_block == NULL)
        return;
    sem = (uint8_t *)Q9X_PbGet32(process->sema_block, Q9X_SEMA_ADDR);
    if (process->os_desc != NULL)
        dequeue(process->os_desc);
    if ((Q9X_PbGet32(sem, SEM_FLAGS) & SEM_F_COUNTING) != 0U) {
        uint32_t count = Q9X_PbGet32(sem, SEM_COUNT);
        q9k_sema_abort_wait(&count, 1);
        Q9X_PbPut32(sem, SEM_COUNT, count);
    }
    process->sema_block = NULL;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SemaInstall
// Description:  Install Q$Sema in both service tables.
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_SemaInstall(void)
{
    (void)Q9X_SvcSet(&Q9X_g.svc, Q9X_SVC_USER | Q9X_SVC_SYSTEM, Q9_SVC_SEMA,
                     (uint32_t)svc_sema, 0U, KERNEL_SERVICE_TAG,
                     Q9X_SVC_EDITION, Q9X_SVC_EDITION);
}
