/*-------------------------------------------------------------------------------------------------
 * File:         q9k_proc.c
 *
 * Description:  Implementation of the target-independent Q9-System process state, PID allocator,
 *               parent/child wait matching, privilege and per-process memory-block helpers
 *               declared in q9k_proc.h. Compiled either as its own translation unit (external
 *               linkage) or included by q9k_proc.h under Q9K_HEADER_ONLY.
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Initial version (23rd kernel_common component)                           | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_HEADER_ONLY
#include "q9k_proc.h"
#endif

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_pid_step
 * Description:  Advances a PID by one within [min_pid, max_pid], wrapping from max_pid to min_pid.
 * Parameter:    uint16_t pid                     current PID in range
 *               uint16_t min_pid                 range lower bound
 *               uint16_t max_pid                 range upper bound
 * Return:       uint16_t                         next PID in range
 *-------------------------------------------------------------------------------------------------*/
Q9K_PRIVATE uint16_t q9k_pid_step(uint16_t pid, uint16_t min_pid, uint16_t max_pid)
{
    if (pid >= max_pid) {
        return min_pid;
    }
    return (uint16_t)(pid + 1U);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_pid_alloc_init
 * Description:  Initializes a wrap-safe PID allocator over the inclusive range [min_pid, max_pid].
 * Parameter:    Q9K_PidAlloc *alloc              allocator state to initialize
 *               uint16_t min_pid                 lowest allocatable PID (>= Q9K_PID_MIN)
 *               uint16_t max_pid                 highest allocatable PID (>= min_pid)
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_pid_alloc_init(Q9K_PidAlloc *alloc, uint16_t min_pid, uint16_t max_pid)
{
    if (alloc == NULL || min_pid < Q9K_PID_MIN || max_pid < min_pid) {
        return Q9K_ERR_PARAM;
    }
    alloc->next_pid = min_pid;
    alloc->min_pid = min_pid;
    alloc->max_pid = max_pid;
    return Q9K_ERR_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_next_pid
 * Description:  Finds the next unused PID in [alloc->min_pid, alloc->max_pid], wrapping from
 *               max_pid to min_pid without ever returning 0. Updates alloc->next_pid on success.
 *               Terminates cleanly with Q9K_PID_NONE (0) when all PIDs in range are in use.
 * Parameter:    Q9K_PidAlloc *alloc              allocator state
 *               Q9K_PidInUseFn in_use            optional occupancy predicate (NULL = all free)
 *               void *ctx                        opaque context forwarded to in_use
 * Return:       uint16_t                         allocated PID, or Q9K_PID_NONE (0) on exhaustion
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint16_t q9k_proc_next_pid(Q9K_PidAlloc *alloc, Q9K_PidInUseFn in_use, void *ctx)
{
    uint32_t span;
    uint32_t tried;
    uint16_t cand;

    if (alloc == NULL || alloc->min_pid < Q9K_PID_MIN || alloc->max_pid < alloc->min_pid) {
        return Q9K_PID_NONE;
    }
    cand = alloc->next_pid;
    if (cand < alloc->min_pid || cand > alloc->max_pid) {
        cand = alloc->min_pid;
    }
    span = (uint32_t)(alloc->max_pid - alloc->min_pid) + 1U;
    for (tried = 0U; tried < span; ++tried) {
        if (in_use == NULL || !in_use(cand, ctx)) {
            alloc->next_pid = q9k_pid_step(cand, alloc->min_pid, alloc->max_pid);
            return cand;
        }
        cand = q9k_pid_step(cand, alloc->min_pid, alloc->max_pid);
    }
    return Q9K_PID_NONE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_pid_valid
 * Description:  Checks whether pid lies in [Q9K_PID_MIN, capacity].
 * Parameter:    uint16_t pid                     process ID to validate
 *               uint16_t capacity                maximum valid PID / table capacity
 * Return:       int                              Q9K_TRUE if valid, Q9K_FALSE otherwise
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_proc_pid_valid(uint16_t pid, uint16_t capacity)
{
    return (pid >= Q9K_PID_MIN && pid <= capacity) ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_is_live
 * Description:  Returns Q9K_TRUE when state represents a live, non-terminated process (ACTIVE,
 *               RUNNING, SLEEPING, WAITING, THREADEND, SUSPENDED, or DEBUG).
 * Parameter:    uint8_t state                    Q9K_PROC_* state code
 * Return:       int                              Q9K_TRUE or Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_proc_is_live(uint8_t state)
{
    switch (state) {
        case Q9K_PROC_ACTIVE:
        case Q9K_PROC_RUNNING:
        case Q9K_PROC_SLEEPING:
        case Q9K_PROC_WAITING:
        case Q9K_PROC_THREADEND:
        case Q9K_PROC_SUSPENDED:
        case Q9K_PROC_DEBUG:
            return Q9K_TRUE;
        default:
            return Q9K_FALSE;
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_can_wait
 * Description:  Returns Q9K_TRUE when a child in state is ready to be collected by Q$Wait
 *               (Q9K_PROC_ZOMBIE or Q9K_PROC_DEAD).
 * Parameter:    uint8_t state                    Q9K_PROC_* state code
 * Return:       int                              Q9K_TRUE or Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_proc_can_wait(uint8_t state)
{
    return (state == Q9K_PROC_ZOMBIE || state == Q9K_PROC_DEAD) ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_state_name
 * Description:  Returns a short diagnostic ASCII name for a Q9K_PROC_* state code.
 * Parameter:    uint8_t state                    Q9K_PROC_* state code
 * Return:       const char *                     static string name (never NULL)
 *-------------------------------------------------------------------------------------------------*/
Q9K_API const char *q9k_proc_state_name(uint8_t state)
{
    switch (state) {
        case Q9K_PROC_FREE:      return "free";
        case Q9K_PROC_ACTIVE:    return "active";
        case Q9K_PROC_RUNNING:   return "running";
        case Q9K_PROC_SLEEPING:  return "sleeping";
        case Q9K_PROC_DEAD:      return "dead";
        case Q9K_PROC_WAITING:   return "waiting";
        case Q9K_PROC_ZOMBIE:    return "zombie";
        case Q9K_PROC_THREADEND: return "threadend";
        case Q9K_PROC_ALLOCATED: return "allocated";
        case Q9K_PROC_SUSPENDED: return "suspended";
        case Q9K_PROC_DEBUG:     return "debug";
        default:                 return "unknown";
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_is_child_match
 * Description:  Checks whether a candidate child matches a parent's Q$Wait filter (wait_for == 0
 *               matches any child of parent_id; non-zero matches only that specific child_id).
 * Parameter:    uint16_t parent_id               waiting parent PID (must be non-zero)
 *               uint16_t child_parent_id         candidate child's recorded parent PID
 *               uint16_t child_id                candidate child's PID
 *               uint32_t wait_for                0 = any child, or specific child PID
 * Return:       int                              Q9K_TRUE if matched, Q9K_FALSE otherwise
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_proc_is_child_match(uint16_t parent_id, uint16_t child_parent_id,
                                    uint16_t child_id, uint32_t wait_for)
{
    if (parent_id == Q9K_PID_NONE || child_id == Q9K_PID_NONE) {
        return Q9K_FALSE;
    }
    if (child_parent_id != parent_id) {
        return Q9K_FALSE;
    }
    if (wait_for != 0U && wait_for != (uint32_t)child_id) {
        return Q9K_FALSE;
    }
    return Q9K_TRUE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_is_superuser
 * Description:  Returns Q9K_TRUE when the low 16-bit user number of owner is Q9K_OWNER_SUPER (0).
 * Parameter:    uint32_t owner                   packed group.user owner word
 * Return:       int                              Q9K_TRUE or Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_proc_is_superuser(uint32_t owner)
{
    return (owner & Q9K_OWNER_USER_MASK) == Q9K_OWNER_SUPER ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_can_control
 * Description:  Checks whether a process with caller_owner is permitted to signal or control a
 *               target process with target_owner (superuser or identical owner).
 * Parameter:    uint32_t caller_owner            caller's packed group.user owner word
 *               uint32_t target_owner            target's packed group.user owner word
 * Return:       int                              Q9K_TRUE if permitted, Q9K_FALSE otherwise
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_proc_can_control(uint32_t caller_owner, uint32_t target_owner)
{
    if (q9k_proc_is_superuser(caller_owner)) {
        return Q9K_TRUE;
    }
    return caller_owner == target_owner ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_exit_trap_status
 * Description:  Computes the standard exit status for a process terminated by trap_num.
 * Parameter:    uint32_t trap_num                hardware trap or exception number
 * Return:       uint32_t                         Q9K_EXIT_TRAP_BASE + trap_num
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_proc_exit_trap_status(uint32_t trap_num)
{
    return Q9K_EXIT_TRAP_BASE + trap_num;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_mem_add
 * Description:  Records a system memory block in the first free slot of a process's block array.
 * Parameter:    Q9K_ProcMemBlock *blocks         per-process memory block array
 *               uint32_t capacity                number of entries in blocks
 *               void *address                    non-NULL block address
 *               size_t size                      granted block size
 * Return:       uint32_t                         Q9K_ERR_OK, Q9K_ERR_PARAM, or Q9K_ERR_MEMFUL
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_proc_mem_add(Q9K_ProcMemBlock *blocks, uint32_t capacity,
                                  void *address, size_t size)
{
    uint32_t i;

    if (blocks == NULL || address == NULL) {
        return Q9K_ERR_PARAM;
    }
    for (i = 0U; i < capacity; ++i) {
        if (blocks[i].address == NULL) {
            blocks[i].address = address;
            blocks[i].size = size;
            return Q9K_ERR_OK;
        }
    }
    return Q9K_ERR_MEMFUL;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_mem_remove
 * Description:  Removes a recorded memory block matching both address and size exactly.
 * Parameter:    Q9K_ProcMemBlock *blocks         per-process memory block array
 *               uint32_t capacity                number of entries in blocks
 *               void *address                    block address
 *               size_t size                      granted block size
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_BPADDR
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_proc_mem_remove(Q9K_ProcMemBlock *blocks, uint32_t capacity,
                                     void *address, size_t size)
{
    uint32_t i;

    if (blocks == NULL || address == NULL) {
        return Q9K_ERR_BPADDR;
    }
    for (i = 0U; i < capacity; ++i) {
        if (blocks[i].address == address && blocks[i].size == size) {
            blocks[i].address = NULL;
            blocks[i].size = 0U;
            return Q9K_ERR_OK;
        }
    }
    return Q9K_ERR_BPADDR;
}
