//-------------------------------------------------------------------------------------------------
// File:         q9k_sched.c
//
// Description:  Scheduler queues. Active queue with Q9 style aging (age = priority on insert, all
//               others age by one), absolute sleep deadlines, tick-driven time slicing.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Named constants instead of numbers                                       | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9k_proc.h"
#include "q9errno.h"
#include "../core/scheduler.h"

/* Interrupt nesting of a process inside a service (system state). */
#define IN_SERVICE_DEPTH 1U

static int may_run(const void *node, const void *context)
{
    const Q9X_Process *process = node;
    const Q9X_Sched *sched = context;
    return process->priority >= sched->min_priority ||
           process->isr_depth > IN_SERVICE_DEPTH;
}

static Q9X_Process *first_runnable(const Q9X_Sched *sched)
{
    return (void *)q9_sched_pick(&sched->active, may_run, sched, -1);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SchedInit
// Description:  Reset the scheduler. The idle (system) process is the running process and is never
//               placed in a queue.
// Parameter:    Q9X_Sched *sched                 scheduler state
//               Q9X_Process *idle                descriptor of the system process
//               uint16_t slice_ticks             clock ticks per time slice
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_SchedInit(Q9X_Sched *sched, Q9X_Process *idle, uint16_t slice_ticks)
{
    q9_sched_init(&sched->active);
    q9_sched_init(&sched->sleeping);
    sched->current = idle;
    sched->idle = idle;
    sched->ticks = 0U;
    sched->now = 0U;
    sched->slice_ticks = slice_ticks;
    sched->slice_left = slice_ticks;
    sched->max_age = 0U;
    sched->min_priority = 0U;
    sched->resched = 0U;
    if (idle != NULL)
        idle->state = Q9X_PROC_RUNNING;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SchedActivate
// Description:  Insert a process into the active queue. Its age becomes its priority, every
//               process already waiting ages by one, and the queue stays sorted by descending age
//               (FIFO among equal ages). Requests a switch when the newcomer outranks the running
//               process.
// Parameter:    Q9X_Sched *sched                 scheduler state
//               Q9X_Process *process             process that is not in any queue
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_SchedActivate(Q9X_Sched *sched, Q9X_Process *process)
{
    process->state = Q9X_PROC_ACTIVE;
    q9_sched_ready(&sched->active, &process->queue_node, sched->min_priority,
                   sched->max_age, Q9_SCHED_AGE_ALL);

    if (!may_run(process, sched))
        return;
    if (sched->current == NULL || sched->current == sched->idle ||
        process->priority > sched->current->priority)
        sched->resched = 1U;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SchedSleep
// Description:  Take a running or unqueued process off the CPU. With ticks > 0 it is entered into
//               the shared deadline queue; with ticks == 0 it sleeps until Q9X_SchedWake is
//               called.
// Parameter:    Q9X_Sched *sched                 scheduler state
//               Q9X_Process *process             process that is not in any queue
//               uint32_t ticks                   sleep time in clock ticks, 0 = indefinitely
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_SchedSleep(Q9X_Sched *sched, Q9X_Process *process, uint32_t ticks)
{
    process->state = Q9X_PROC_SLEEPING;
    process->deadline = ticks ? sched->now + ticks : UINT64_MAX;
    if (process == sched->current)
        sched->resched = 1U;
    if (ticks)
        q9_sched_insert(&sched->sleeping, &process->queue_node, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SchedWake
// Description:  Wake a sleeping process before its time is up (or from an indefinite sleep) and
//               activate it.
// Parameter:    Q9X_Sched *sched                 scheduler state
//               Q9X_Process *process             sleeping process
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_IPRCID when the process is
//                                                not sleeping.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_SchedWake(Q9X_Sched *sched, Q9X_Process *process)
{
    if (process == NULL || process->state != Q9X_PROC_SLEEPING)
        return Q9_ERR_IPRCID;
    Q9X_SchedRemove(sched, process);
    Q9X_SchedActivate(sched, process);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SchedRemove
// Description:  Unlink a process from the active or the sleep queue, e.g. before it is killed. The process state
//               is left to the caller.
// Parameter:    Q9X_Sched *sched                 scheduler state
//               Q9X_Process *process             any process; unqueued ones are left alone
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_SchedRemove(Q9X_Sched *sched, Q9X_Process *process)
{
    (void)sched;
    q9_sched_remove(&process->link);
    process->deadline = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SchedTick
// Description:  Clock tick: advance time, wake due sleepers and charge the running process. A
//               switch is requested when the slice is used up and somebody is waiting, or when the
//               idle process runs although work is queued.
// Parameter:    Q9X_Sched *sched                 scheduler state
// Return:       int                              Non-zero when a process switch should happen.
//-------------------------------------------------------------------------------------------------
int Q9X_SchedTick(Q9X_Sched *sched)
{
    ++sched->ticks;
    ++sched->now;
    Q9X_Process *head;
    while ((head = (void *)q9_sched_due(&sched->sleeping, sched->now)))
        Q9X_SchedActivate(sched, head);

    if (sched->current != NULL && sched->current != sched->idle) {
        ++sched->current->ticks;
        sched->slice_left = (uint16_t)q9_sched_charge(sched->slice_left, 1);
        if (sched->slice_left == 0U && first_runnable(sched) != NULL)
            sched->resched = 1U;
    } else if (first_runnable(sched) != NULL) {
        sched->resched = 1U;
    }
    return sched->resched != 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SchedSetMinPriority
// Description:  Change the minimum priority (Q$Setsys of the system variable). When it drops,
//               waiting processes that may run now get the CPU at the next opportunity.
// Parameter:    Q9X_Sched *sched                 scheduler state
//               uint16_t priority                new minimum priority, 0 = none
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_SchedSetMinPriority(Q9X_Sched *sched, uint16_t priority)
{
    sched->min_priority = priority;
    if (first_runnable(sched) != NULL)
        sched->resched = 1U;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SchedSwitch
// Description:  Pick the next process. A still-running current process goes back into the active
//               queue first; the first process of the queue (highest age) that may run wins, the
//               idle process runs when there is none.
// Parameter:    Q9X_Sched *sched                 scheduler state
// Return:       Q9X_Process *                    The new current process (may be the same as
//                                                before).
//-------------------------------------------------------------------------------------------------
Q9X_Process *Q9X_SchedSwitch(Q9X_Sched *sched)
{
    Q9X_Process *previous = sched->current;
    Q9X_Process *next;

    if (previous != NULL && previous != sched->idle &&
        previous->state == Q9X_PROC_RUNNING)
        Q9X_SchedActivate(sched, previous);

    next = first_runnable(sched);
    if (next == NULL)
        next = sched->idle;
    else
        q9_sched_remove(&next->link);
    next->state = Q9X_PROC_RUNNING;
    sched->current = next;
    sched->slice_left = sched->slice_ticks;
    sched->resched = 0U;
    return next;
}
