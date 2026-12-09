//-------------------------------------------------------------------------------------------------
// File:         q9x86_sched.c
//
// Description:  Scheduler queues. Active queue with Q9 style aging (age = priority on insert, all
//               others age by one), sleep queue as a delta list, tick-driven time slicing.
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

#include "q9x86_proc.h"
#include "q9x86_errno.h"

/* Interrupt nesting of a process inside a service (system state). */
#define IN_SERVICE_DEPTH 1U

/* ---- queue primitives ---------------------------------------------------- */

//-------------------------------------------------------------------------------------------------
// Function:     q_init
// Description:  Make a link an empty queue / an unqueued node.
// Parameter:    Q9X_QLink *link                  queue head or node
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void q_init(Q9X_QLink *link)
{
    link->next = link;
    link->prev = link;
}

//-------------------------------------------------------------------------------------------------
// Function:     q_empty
// Description:  Non-zero when the queue has no members.
// Parameter:    const Q9X_QLink *queue           queue head
// Return:       int                              non-zero when empty
//-------------------------------------------------------------------------------------------------
static int q_empty(const Q9X_QLink *queue)
{
    return queue->next == queue;
}

//-------------------------------------------------------------------------------------------------
// Function:     q_remove
// Description:  Unlink a node; the node points to itself afterwards.
// Parameter:    Q9X_QLink *node                  directory node
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void q_remove(Q9X_QLink *node)
{
    node->prev->next = node->next;
    node->next->prev = node->prev;
    q_init(node);
}

//-------------------------------------------------------------------------------------------------
// Function:     q_insert_before
// Description:  Insert node directly in front of position.
// Parameter:    Q9X_QLink *position              node to insert before
//               Q9X_QLink *node                  directory node
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void q_insert_before(Q9X_QLink *position, Q9X_QLink *node)
{
    node->prev = position->prev;
    node->next = position;
    position->prev->next = node;
    position->prev = node;
}

//-------------------------------------------------------------------------------------------------
// Function:     may_run
// Description:  Whether a queued process may get the CPU: at or above the minimum priority, or
//               inside a service (system state is exempt).
// Parameter:    const Q9X_Sched *sched           scheduler state
//               const Q9X_Process *process       process
// Return:       int                              non-zero when it may run
//-------------------------------------------------------------------------------------------------
static int may_run(const Q9X_Sched *sched, const Q9X_Process *process)
{
    return process->priority >= sched->min_priority ||
           process->isr_depth > IN_SERVICE_DEPTH;
}

//-------------------------------------------------------------------------------------------------
// Function:     first_runnable
// Description:  First process of the active queue that may run, or NULL.
// Parameter:    const Q9X_Sched *sched           scheduler state
// Return:       Q9X_Process *                    process or NULL
//-------------------------------------------------------------------------------------------------
static Q9X_Process *first_runnable(const Q9X_Sched *sched)
{
    const Q9X_QLink *link;

    for (link = sched->active.next; link != &sched->active; link = link->next) {
        if (may_run(sched, (const Q9X_Process *)link))
            return (Q9X_Process *)link;
    }
    return NULL;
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
    q_init(&sched->active);
    q_init(&sched->sleeping);
    sched->current = idle;
    sched->idle = idle;
    sched->ticks = 0U;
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
    Q9X_QLink *link;

    /* Age everybody who is already waiting (anti-starvation). */
    for (link = sched->active.next; link != &sched->active; link = link->next) {
        Q9X_Process *waiting = (Q9X_Process *)link;
        uint16_t limit = sched->max_age != 0U ? sched->max_age : UINT16_MAX;

        if (waiting->age < limit)
            ++waiting->age;
    }

    process->age = process->priority;
    process->state = Q9X_PROC_ACTIVE;
    for (link = sched->active.next;
         link != &sched->active && ((Q9X_Process *)link)->age >= process->age;
         link = link->next) {
        /* skip everybody with an equal or higher age */
    }
    q_insert_before(link, &process->link);

    if (!may_run(sched, process))
        return;
    if (sched->current == NULL || sched->current == sched->idle ||
        process->priority > sched->current->priority)
        sched->resched = 1U;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SchedSleep
// Description:  Take a running or unqueued process off the CPU. With ticks > 0 it is entered into
//               the delta-encoded sleep queue; with ticks == 0 it sleeps until Q9X_SchedWake is
//               called.
// Parameter:    Q9X_Sched *sched                 scheduler state
//               Q9X_Process *process             process that is not in any queue
//               uint32_t ticks                   sleep time in clock ticks, 0 = indefinitely
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_SchedSleep(Q9X_Sched *sched, Q9X_Process *process, uint32_t ticks)
{
    Q9X_QLink *link;
    uint32_t remaining = ticks;

    process->state = Q9X_PROC_SLEEPING;
    process->sleep_delta = 0U;
    if (process == sched->current)
        sched->resched = 1U;
    if (ticks == 0U)
        return;

    /* Walk the delta list until the wake-up time is reached. */
    for (link = sched->sleeping.next; link != &sched->sleeping; link = link->next) {
        Q9X_Process *sleeper = (Q9X_Process *)link;

        if (remaining < sleeper->sleep_delta)
            break;
        remaining -= sleeper->sleep_delta;
    }
    process->sleep_delta = remaining;
    if (link != &sched->sleeping)
        ((Q9X_Process *)link)->sleep_delta -= remaining;
    q_insert_before(link, &process->link);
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
// Description:  Unlink a process from the active or the sleep queue, e.g. before it is killed. A
//               timed sleeper hands its remaining delta to its successor. The process state is
//               left to the caller.
// Parameter:    Q9X_Sched *sched                 scheduler state
//               Q9X_Process *process             any process; unqueued ones are left alone
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_SchedRemove(Q9X_Sched *sched, Q9X_Process *process)
{
    if (process->link.next == &process->link)
        return;
    if (process->state == Q9X_PROC_SLEEPING &&
        process->link.next != &sched->sleeping)
        ((Q9X_Process *)process->link.next)->sleep_delta
            += process->sleep_delta;
    process->sleep_delta = 0U;
    q_remove(&process->link);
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

    /* Only the head of the delta list counts down. */
    if (!q_empty(&sched->sleeping)) {
        Q9X_Process *head = (Q9X_Process *)sched->sleeping.next;

        if (head->sleep_delta > 0U)
            --head->sleep_delta;
        while (!q_empty(&sched->sleeping)) {
            head = (Q9X_Process *)sched->sleeping.next;
            if (head->sleep_delta != 0U)
                break;
            q_remove(&head->link);
            Q9X_SchedActivate(sched, head);
        }
    }

    if (sched->current != NULL && sched->current != sched->idle) {
        ++sched->current->ticks;
        if (sched->slice_left > 0U)
            --sched->slice_left;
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
        q_remove(&next->link);
    next->state = Q9X_PROC_RUNNING;
    sched->current = next;
    sched->slice_left = sched->slice_ticks;
    sched->resched = 0U;
    return next;
}
