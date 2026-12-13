//-------------------------------------------------------------------------------------------------
// File:         q9k_arena.c
//
// Description:  System memory arena. Free blocks are kept in one address-sorted list and merged
//               with their neighbours; requests are served from the highest fitting block.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9k_arena.h"
#include "q9errno.h"

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ArenaRound
// Description:  Round a size up to the arena granule; returns 0 on overflow.
// Parameter:    size_t size                      size in bytes
// Return:       size_t                           rounded size, 0 on overflow
//-------------------------------------------------------------------------------------------------
size_t Q9X_ArenaRound(size_t size)
{
    size_t rounded = (size + (Q9X_ARENA_GRANULE - 1U))
        & ~(size_t)(Q9X_ARENA_GRANULE - 1U);

    return rounded < size ? 0U : rounded;
}

//-------------------------------------------------------------------------------------------------
// Function:     insert_free
// Description:  Link [address, address+size) into the free list and merge it with directly
//               adjacent free blocks.
// Parameter:    Q9X_Arena *arena                 arena control block
//               uintptr_t address                granule-aligned start of the block
//               size_t size                      granule-aligned size, > 0
// Return:       uint32_t                         Q9_ERR_OK, or Q9_ERR_BPADDR when the block
//                                                overlaps free memory.
//-------------------------------------------------------------------------------------------------
static uint32_t insert_free(Q9X_Arena *arena, uintptr_t address, size_t size)
{
    Q9X_ArenaBlock *previous = NULL;
    Q9X_ArenaBlock *current = arena->free_list;
    Q9X_ArenaBlock *block = (Q9X_ArenaBlock *)address;

    /* Find the neighbours: previous < address < current. */
    while (current != NULL && (uintptr_t)current < address) {
        previous = current;
        current = current->next;
    }
    if (previous != NULL && (uintptr_t)previous + previous->size > address)
        return Q9_ERR_BPADDR;
    if (current != NULL && address + size > (uintptr_t)current)
        return Q9_ERR_BPADDR;

    block->size = size;
    block->next = current;
    if (previous == NULL)
        arena->free_list = block;
    else
        previous->next = block;

    /* Merge with the following block, then with the preceding one. */
    if (current != NULL && address + size == (uintptr_t)current) {
        block->size += current->size;
        block->next = current->next;
    }
    if (previous != NULL && (uintptr_t)previous + previous->size == address) {
        previous->size += block->size;
        previous->next = block->next;
    }
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ArenaInit
// Description:  Reset an arena to the empty state.
// Parameter:    Q9X_Arena *arena                 arena control block
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_ArenaInit(Q9X_Arena *arena)
{
    arena->free_list = NULL;
    arena->total_size = 0U;
    arena->free_size = 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ArenaAddRegion
// Description:  Add a RAM region to the arena. Start is rounded up and end rounded down to the
//               granule.
// Parameter:    Q9X_Arena *arena                 arena control block
//               void *base                       start of the region
//               size_t size                      size of the region in bytes
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_PARAM (region too small) or
//                                                Q9_ERR_BPADDR (overlap).
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ArenaAddRegion(Q9X_Arena *arena, void *base, size_t size)
{
    uintptr_t start = (uintptr_t)base;
    uintptr_t end = start + size;
    uint32_t error;

    if (arena == NULL || base == NULL || end < start)
        return Q9_ERR_PARAM;
    start = (start + (Q9X_ARENA_GRANULE - 1U)) & ~(uintptr_t)(Q9X_ARENA_GRANULE - 1U);
    end &= ~(uintptr_t)(Q9X_ARENA_GRANULE - 1U);
    if (end <= start)
        return Q9_ERR_PARAM;

    error = insert_free(arena, start, (size_t)(end - start));
    if (error == Q9_ERR_OK) {
        arena->total_size += (size_t)(end - start);
        arena->free_size += (size_t)(end - start);
    }
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ArenaAlloc
// Description:  Allocate memory from the highest free block that fits. The block is carved from
//               the end of the free block, so the list needs no relinking unless the block is used
//               up completely.
// Parameter:    Q9X_Arena *arena                 arena control block
//               size_t *size                     in: requested bytes, out: granted bytes (rounded
//                                                up)
//               void **block                     receives the block address
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_PARAM (zero/overflowing size)
//                                                or Q9_ERR_MEMFUL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ArenaAlloc(Q9X_Arena *arena, size_t *size, void **block)
{
    Q9X_ArenaBlock *previous = NULL;
    Q9X_ArenaBlock *current;
    Q9X_ArenaBlock *best = NULL;
    Q9X_ArenaBlock *best_previous = NULL;
    size_t need;

    if (arena == NULL || size == NULL || block == NULL)
        return Q9_ERR_PARAM;
    need = Q9X_ArenaRound(*size);
    if (need == 0U)
        return Q9_ERR_PARAM;

    /* Remember the last (highest) block that is large enough. */
    for (current = arena->free_list; current != NULL; current = current->next) {
        if (current->size >= need) {
            best = current;
            best_previous = previous;
        }
        previous = current;
    }
    if (best == NULL)
        return Q9_ERR_MEMFUL;

    if (best->size == need) {
        /* Exact fit: unlink the whole block. */
        if (best_previous == NULL)
            arena->free_list = best->next;
        else
            best_previous->next = best->next;
        *block = best;
    } else {
        /* Carve the request from the end of the free block. */
        best->size -= need;
        *block = (void *)((uintptr_t)best + best->size);
    }
    arena->free_size -= need;
    *size = need;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ArenaFree
// Description:  Return a block to the arena.
// Parameter:    Q9X_Arena *arena                 arena control block
//               void *block                      block address as returned by Q9X_ArenaAlloc
//               size_t size                      block size (rounded up to the granule like on
//                                                allocation)
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_PARAM or Q9_ERR_BPADDR
//                                                (misaligned or already free).
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ArenaFree(Q9X_Arena *arena, void *block, size_t size)
{
    size_t need;
    uint32_t error;

    if (arena == NULL || block == NULL)
        return Q9_ERR_PARAM;
    need = Q9X_ArenaRound(size);
    if (need == 0U)
        return Q9_ERR_PARAM;
    if (((uintptr_t)block & (Q9X_ARENA_GRANULE - 1U)) != 0U)
        return Q9_ERR_BPADDR;
    if (need > arena->total_size - arena->free_size)
        return Q9_ERR_BPADDR;

    error = insert_free(arena, (uintptr_t)block, need);
    if (error == Q9_ERR_OK)
        arena->free_size += need;
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ArenaLargestFree
// Description:  Find the size of the largest contiguous free block.
// Parameter:    const Q9X_Arena *arena           arena control block
// Return:       size_t                           Size in bytes, 0 when nothing is free.
//-------------------------------------------------------------------------------------------------
size_t Q9X_ArenaLargestFree(const Q9X_Arena *arena)
{
    const Q9X_ArenaBlock *current;
    size_t largest = 0U;

    for (current = arena->free_list; current != NULL; current = current->next) {
        if (current->size > largest)
            largest = current->size;
    }
    return largest;
}
