/*
 * File:        q9x86_proc.c
 * Description: Process table: descriptor allocation, ID lookup, release
 *              and the per-process list of system memory blocks.
 * Owner:       afoe
 * Version:     0.2.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 *   2    2026-11-14  fbl   Q9X_ProcMemAdd / Q9X_ProcMemRemove.
 */

#include "q9x86_proc.h"
#include "q9x86_errno.h"
#include "q9x86_string.h"

/*
 * Q9X_ProcTableInit
 * Bind a process table to its descriptor storage; all slots become free.
 *
 * Parameters:
 *   table    - process table
 *   storage  - array of capacity descriptors
 *   capacity - number of descriptors
 * Returns:
 *   Nothing.
 */
void Q9X_ProcTableInit(Q9X_ProcTable *table, Q9X_Process *storage,
                       uint16_t capacity)
{
    table->slots = storage;
    table->capacity = capacity;
    table->in_use = 0U;
    memset(storage, 0, (size_t)capacity * sizeof(*storage));
}

/*
 * Q9X_ProcAlloc
 * Take the lowest free slot. The descriptor is zeroed, its link points to
 * itself and its ID is slot index + 1 (ID 0 is never valid).
 *
 * Parameters:
 *   table   - process table
 *   process - receives the descriptor
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_PRCFUL.
 */
uint32_t Q9X_ProcAlloc(Q9X_ProcTable *table, Q9X_Process **process)
{
    uint16_t i;

    for (i = 0U; i < table->capacity; ++i) {
        Q9X_Process *p = &table->slots[i];

        if (p->state != Q9X_PROC_FREE)
            continue;
        memset(p, 0, sizeof(*p));
        p->link.next = &p->link;
        p->link.prev = &p->link;
        p->id = (uint16_t)(i + 1U);
        p->state = Q9X_PROC_SLEEPING;      /* owned, not yet scheduled */
        ++table->in_use;
        *process = p;
        return Q9_ERR_OK;
    }
    return Q9_ERR_PRCFUL;
}

/*
 * Q9X_ProcLookup
 * Translate a process ID into its descriptor.
 *
 * Parameters:
 *   table - process table
 *   id    - process ID
 * Returns:
 *   The descriptor, or NULL for ID 0, out-of-range or free slots.
 */
Q9X_Process *Q9X_ProcLookup(const Q9X_ProcTable *table, uint16_t id)
{
    if (id == 0U || id > table->capacity)
        return NULL;
    if (table->slots[id - 1U].state == Q9X_PROC_FREE)
        return NULL;
    return &table->slots[id - 1U];
}

/*
 * Q9X_ProcFree
 * Release a descriptor. The process must already be off all queues.
 *
 * Parameters:
 *   table   - process table
 *   process - descriptor from this table
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_IPRCID (foreign pointer, free or still queued slot).
 */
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

/*
 * Q9X_ProcMemAdd
 * Remember a system memory block in the process descriptor so that it
 * can be returned automatically when the process ends.
 *
 * Parameters:
 *   process - owning process
 *   address - block address
 *   size    - granted block size
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_MEMFUL when all entries are in use.
 */
uint32_t Q9X_ProcMemAdd(Q9X_Process *process, void *address, size_t size)
{
    uint32_t i;

    for (i = 0U; i < Q9X_PROC_MEMBLOCKS; ++i) {
        if (process->blocks[i].address == NULL) {
            process->blocks[i].address = address;
            process->blocks[i].size = size;
            return Q9_ERR_OK;
        }
    }
    return Q9_ERR_MEMFUL;
}

/*
 * Q9X_ProcMemRemove
 * Drop a block from the list before it is returned to the arena. Only
 * whole blocks can be returned.
 *
 * Parameters:
 *   process - owning process
 *   address - block address
 *   size    - block size as granted
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_BPADDR when the process does not own such a block.
 */
uint32_t Q9X_ProcMemRemove(Q9X_Process *process, void *address, size_t size)
{
    uint32_t i;

    if (address == NULL)
        return Q9_ERR_BPADDR;
    for (i = 0U; i < Q9X_PROC_MEMBLOCKS; ++i) {
        if (process->blocks[i].address == address &&
            process->blocks[i].size == size) {
            process->blocks[i].address = NULL;
            process->blocks[i].size = 0U;
            return Q9_ERR_OK;
        }
    }
    return Q9_ERR_BPADDR;
}
