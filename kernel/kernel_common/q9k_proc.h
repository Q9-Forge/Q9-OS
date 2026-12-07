/*-------------------------------------------------------------------------------------------------
 * File:         q9k_proc.h
 *
 * Description:  Target-independent Q9-System process states, PID allocation (wrap-safe 16-bit
 *               PID scanner), parent/child wait matching, owner/superuser privilege checks, and
 *               per-process system memory block tracking.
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
 * 26-12-07| 0.10| Initial version (23rd kernel_common component)                           | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_PROC_H
#define Q9K_PROC_H

#include "q9k_base.h"
#include "q9k_errno.h"

/* Process states shared across Q9-OS kernels. */
#define Q9K_PROC_FREE      0U  /* descriptor slot unused */
#define Q9K_PROC_ACTIVE    1U  /* waiting in the active queue */
#define Q9K_PROC_RUNNING   2U  /* owns the CPU */
#define Q9K_PROC_SLEEPING  3U  /* timed or indefinite sleep */
#define Q9K_PROC_DEAD      4U  /* terminated, resources not yet released */
#define Q9K_PROC_WAITING   5U  /* in Q$Wait until a child terminates */
#define Q9K_PROC_ZOMBIE    6U  /* released, status kept for the parent */
#define Q9K_PROC_THREADEND 7U  /* main thread ended, other threads still run */
#define Q9K_PROC_ALLOCATED 8U  /* descriptor from Q$Allprc, never runs */
#define Q9K_PROC_SUSPENDED 9U  /* stopped by Q$Sspd until activated */
#define Q9K_PROC_DEBUG     10U /* debugged process waiting for its debugger */

/* Process ID, owner and fault exit-status constants. */
#define Q9K_PID_NONE        0U      /* invalid / no process ID */
#define Q9K_PID_MIN         1U      /* lowest valid process ID */
#define Q9K_PID_MAX         0xFFFFU /* process and thread IDs are 16 bits */
#define Q9K_OWNER_USER_MASK 0xFFFFU /* owner group.user: user number in low 16 bits */
#define Q9K_OWNER_SUPER     0U      /* superuser number (user 0) */
#define Q9K_EXIT_TRAP_BASE  0x100U  /* exit status of a process killed by trap n: base + n */

/* Callback for q9k_proc_next_pid: return non-zero when pid is already allocated. */
typedef int (*Q9K_PidInUseFn)(uint16_t pid, void *ctx);

/* Wrap-safe 16-bit PID allocator state over [min_pid, max_pid]. */
typedef struct Q9K_PidAlloc {
    uint16_t next_pid;
    uint16_t min_pid;
    uint16_t max_pid;
} Q9K_PidAlloc;

/* One block of system memory owned by a process (Q$SRqMem). */
typedef struct Q9K_ProcMemBlock {
    void  *address; /* NULL = unused entry */
    size_t size;
} Q9K_ProcMemBlock;

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_pid_alloc_init
 * Description:  Initializes a wrap-safe PID allocator over the inclusive range [min_pid, max_pid].
 * Parameter:    Q9K_PidAlloc *alloc              allocator state to initialize
 *               uint16_t min_pid                 lowest allocatable PID (>= Q9K_PID_MIN)
 *               uint16_t max_pid                 highest allocatable PID (>= min_pid)
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_pid_alloc_init(Q9K_PidAlloc *alloc, uint16_t min_pid, uint16_t max_pid);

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
Q9K_API uint16_t q9k_proc_next_pid(Q9K_PidAlloc *alloc, Q9K_PidInUseFn in_use, void *ctx);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_pid_valid
 * Description:  Checks whether pid lies in [Q9K_PID_MIN, capacity].
 * Parameter:    uint16_t pid                     process ID to validate
 *               uint16_t capacity                maximum valid PID / table capacity
 * Return:       int                              Q9K_TRUE if valid, Q9K_FALSE otherwise
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_proc_pid_valid(uint16_t pid, uint16_t capacity);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_is_live
 * Description:  Returns Q9K_TRUE when state represents a live, non-terminated process (ACTIVE,
 *               RUNNING, SLEEPING, WAITING, THREADEND, SUSPENDED, or DEBUG).
 * Parameter:    uint8_t state                    Q9K_PROC_* state code
 * Return:       int                              Q9K_TRUE or Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_proc_is_live(uint8_t state);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_can_wait
 * Description:  Returns Q9K_TRUE when a child in state is ready to be collected by Q$Wait
 *               (Q9K_PROC_ZOMBIE or Q9K_PROC_DEAD).
 * Parameter:    uint8_t state                    Q9K_PROC_* state code
 * Return:       int                              Q9K_TRUE or Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_proc_can_wait(uint8_t state);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_state_name
 * Description:  Returns a short diagnostic ASCII name for a Q9K_PROC_* state code.
 * Parameter:    uint8_t state                    Q9K_PROC_* state code
 * Return:       const char *                     static string name (never NULL)
 *-------------------------------------------------------------------------------------------------*/
Q9K_API const char *q9k_proc_state_name(uint8_t state);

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
                                    uint16_t child_id, uint32_t wait_for);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_is_superuser
 * Description:  Returns Q9K_TRUE when the low 16-bit user number of owner is Q9K_OWNER_SUPER (0).
 * Parameter:    uint32_t owner                   packed group.user owner word
 * Return:       int                              Q9K_TRUE or Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_proc_is_superuser(uint32_t owner);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_can_control
 * Description:  Checks whether a process with caller_owner is permitted to signal or control a
 *               target process with target_owner (superuser or identical owner).
 * Parameter:    uint32_t caller_owner            caller's packed group.user owner word
 *               uint32_t target_owner            target's packed group.user owner word
 * Return:       int                              Q9K_TRUE if permitted, Q9K_FALSE otherwise
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_proc_can_control(uint32_t caller_owner, uint32_t target_owner);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_proc_exit_trap_status
 * Description:  Computes the standard exit status for a process terminated by trap_num.
 * Parameter:    uint32_t trap_num                hardware trap or exception number
 * Return:       uint32_t                         Q9K_EXIT_TRAP_BASE + trap_num
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_proc_exit_trap_status(uint32_t trap_num);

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
                                  void *address, size_t size);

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
                                     void *address, size_t size);

#ifdef Q9K_HEADER_ONLY
#include "q9k_proc.c"
#endif

#endif /* Q9K_PROC_H */
