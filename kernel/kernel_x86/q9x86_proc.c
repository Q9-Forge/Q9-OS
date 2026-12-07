//-------------------------------------------------------------------------------------------------
// File:         q9x86_proc.c
//
// Description:  Process table: descriptor allocation, ID lookup, release and the per-process list
//               of system memory blocks.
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
// 26-12-07| 0.11| Delegate PID scan/validation and memory-block tracking to q9k_proc       | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_proc.h"
#include "q9x86_errno.h"
#include "q9x86_string.h"

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ProcTableInit
// Description:  Bind a process table to its descriptor storage; all slots become free.
// Parameter:    Q9X_ProcTable *table             process table
//               Q9X_Process *storage             array of capacity descriptors
//               uint16_t capacity                number of descriptors
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_ProcTableInit(Q9X_ProcTable *table, Q9X_Process *storage,
                       uint16_t capacity)
{
    table->slots = storage;
    table->capacity = capacity;
    table->in_use = 0U;
    memset(storage, 0, (size_t)capacity * sizeof(*storage));
}

//-------------------------------------------------------------------------------------------------
// Function:     proc_slot_in_use
// Description:  Q9K_PidInUseFn callback checking whether the descriptor slot for pid is occupied.
// Parameter:    uint16_t pid                     1-based candidate process ID
//               void *ctx                        pointer to const Q9X_ProcTable
// Return:       int                              1 when occupied, 0 when free
//-------------------------------------------------------------------------------------------------
static int proc_slot_in_use(uint16_t pid, void *ctx)
{
    const Q9X_ProcTable *table = (const Q9X_ProcTable *)ctx;

    return table->slots[pid - 1U].state != Q9X_PROC_FREE;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ProcAlloc
// Description:  Take the lowest free slot. The descriptor is zeroed, its link points to itself and
//               its ID is slot index + 1 (ID 0 is never valid).
// Parameter:    Q9X_ProcTable *table             process table
//               Q9X_Process **process            receives the descriptor
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_PRCFUL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ProcAlloc(Q9X_ProcTable *table, Q9X_Process **process)
{
    Q9K_PidAlloc alloc;
    uint16_t pid;
    Q9X_Process *p;

    if (q9k_pid_alloc_init(&alloc, Q9K_PID_MIN, table->capacity) != Q9K_ERR_OK)
        return Q9_ERR_PRCFUL;
    pid = q9k_proc_next_pid(&alloc, proc_slot_in_use, table);
    if (pid == Q9K_PID_NONE)
        return Q9_ERR_PRCFUL;
    p = &table->slots[pid - 1U];
    memset(p, 0, sizeof(*p));
    p->link.next = &p->link;
    p->link.prev = &p->link;
    p->id = pid;
    p->state = Q9X_PROC_SLEEPING;      /* owned, not yet scheduled */
    ++table->in_use;
    *process = p;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ProcLookup
// Description:  Translate a process ID into its descriptor.
// Parameter:    const Q9X_ProcTable *table       process table
//               uint16_t id                      process ID
// Return:       Q9X_Process *                    The descriptor, or NULL for ID 0, out-of-range or
//                                                free slots.
//-------------------------------------------------------------------------------------------------
Q9X_Process *Q9X_ProcLookup(const Q9X_ProcTable *table, uint16_t id)
{
    if (!q9k_proc_pid_valid(id, table->capacity))
        return NULL;
    if (table->slots[id - 1U].state == Q9X_PROC_FREE)
        return NULL;
    return &table->slots[id - 1U];
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ProcFree
// Description:  Release a descriptor. The process must already be off all queues.
// Parameter:    Q9X_ProcTable *table             process table
//               Q9X_Process *process             descriptor from this table
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_IPRCID (foreign pointer, free
//                                                or still queued slot).
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ProcFree(Q9X_ProcTable *table, Q9X_Process *process)
{
    if (process == NULL || process < table->slots ||
        process >= table->slots + table->capacity ||
        process->state == Q9X_PROC_FREE ||
        process->link.next != &process->link)
        return Q9_ERR_IPRCID;
    process->state = Q9X_PROC_FREE;
    --table->in_use;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ProcMemAdd
// Description:  Remember a system memory block in the process descriptor so that it can be
//               returned automatically when the process ends.
// Parameter:    Q9X_Process *process             owning process
//               void *address                    block address
//               size_t size                      granted block size
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_MEMFUL when all entries are
//                                                in use.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ProcMemAdd(Q9X_Process *process, void *address, size_t size)
{
    return q9k_proc_mem_add(process->blocks, Q9X_PROC_MEMBLOCKS, address, size);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ProcMemRemove
// Description:  Drop a block from the list before it is returned to the arena. Only whole blocks
//               can be returned.
// Parameter:    Q9X_Process *process             owning process
//               void *address                    block address
//               size_t size                      block size as granted
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_BPADDR when the process does
//                                                not own such a block.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ProcMemRemove(Q9X_Process *process, void *address, size_t size)
{
    return q9k_proc_mem_remove(process->blocks, Q9X_PROC_MEMBLOCKS, address, size);
}
