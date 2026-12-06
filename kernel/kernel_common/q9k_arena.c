/*-------------------------------------------------------------------------------------------------
 * File:         q9k_arena.c
 *
 * Description:  System memory arena implementation (see q9k_arena.h). Free blocks are kept in one
 *               address-sorted list and merged with their neighbours; requests are served from
 *               the highest fitting block. Compiled once per program, or pulled in by the header
 *               in header-only mode (Q9K_HEADER_ONLY, see q9k_base.h).
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include "q9k_arena.h"

#ifndef Q9K_ARENA_C
#define Q9K_ARENA_C

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_arena_round_up
 * Description:  Rounds a size up to Q9K_ARENA_GRANULE; returns 0 on overflow or zero input.
 * Parameter:    size_t size                      size in bytes
 * Return:       size_t                           rounded size, 0 on overflow
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API size_t q9k_arena_round_up(size_t size)
{
    size_t rounded = (size + (Q9K_ARENA_GRANULE - 1U))
        & ~(size_t)(Q9K_ARENA_GRANULE - 1U);

    return (rounded < size) ? 0U : rounded;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_arena_insert_free
 * Description:  Links [address, address+size) into the address-sorted free list and merges it
 *               with directly adjacent free blocks.
 * Parameter:    Q9K_Arena *arena                 arena control block
 *               uintptr_t address                granule-aligned start of the block
 *               size_t size                      granule-aligned size, > 0
 * Return:       uint32_t                         Q9K_ARENA_OK, or Q9K_ARENA_ERR_BPADDR on
 *                                                address wrap or overlap with free memory
 *-------------------------------------------------------------------------------------------------
 */
Q9K_PRIVATE uint32_t q9k_arena_insert_free(Q9K_Arena *arena, uintptr_t address, size_t size)
{
    Q9K_ArenaBlock *previous = NULL;
    Q9K_ArenaBlock *current = arena->free_list;
    Q9K_ArenaBlock *block = (Q9K_ArenaBlock *)address;

    if (address + size < address)
        return Q9K_ARENA_ERR_BPADDR;

    /* Find the neighbours: previous < address < current. */
    while (current != NULL && (uintptr_t)current < address) {
        previous = current;
        current = current->next;
    }
    if (previous != NULL && (uintptr_t)previous + previous->size > address)
        return Q9K_ARENA_ERR_BPADDR;
    if (current != NULL && address + size > (uintptr_t)current)
        return Q9K_ARENA_ERR_BPADDR;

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
    return Q9K_ARENA_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_arena_init
 * Description:  Resets an arena to the empty state.
 * Parameter:    Q9K_Arena *arena                 arena control block
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API void q9k_arena_init(Q9K_Arena *arena)
{
    if (arena == NULL)
        return;
    arena->free_list = NULL;
    arena->total_size = 0U;
    arena->free_size = 0U;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_arena_add_region
 * Description:  Adds a RAM region to the arena. Start is rounded up and end is rounded down to
 *               Q9K_ARENA_GRANULE.
 * Parameter:    Q9K_Arena *arena                 arena control block
 *               void *base                       start of the region
 *               size_t size                      size of the region in bytes
 * Return:       uint32_t                         Q9K_ARENA_OK, Q9K_ARENA_ERR_PARAM (region too
 *                                                small or wraps) or Q9K_ARENA_ERR_BPADDR (overlap)
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_arena_add_region(Q9K_Arena *arena, void *base, size_t size)
{
    uintptr_t raw_start = (uintptr_t)base;
    uintptr_t end = raw_start + size;
    uintptr_t start;
    uint32_t error;

    if (arena == NULL || base == NULL || end < raw_start)
        return Q9K_ARENA_ERR_PARAM;
    start = (raw_start + (Q9K_ARENA_GRANULE - 1U))
        & ~(uintptr_t)(Q9K_ARENA_GRANULE - 1U);
    if (start < raw_start)
        return Q9K_ARENA_ERR_PARAM;
    end &= ~(uintptr_t)(Q9K_ARENA_GRANULE - 1U);
    if (end <= start)
        return Q9K_ARENA_ERR_PARAM;

    error = q9k_arena_insert_free(arena, start, (size_t)(end - start));
    if (error == Q9K_ARENA_OK) {
        arena->total_size += (size_t)(end - start);
        arena->free_size += (size_t)(end - start);
    }
    return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_arena_alloc
 * Description:  Allocates memory from the highest free block that fits. The block is carved from
 *               the end of the free block so the list needs no relinking unless used completely.
 * Parameter:    Q9K_Arena *arena                 arena control block
 *               size_t *size                     in: requested bytes, out: granted bytes
 *               void **block                     receives the block address
 * Return:       uint32_t                         Q9K_ARENA_OK, Q9K_ARENA_ERR_PARAM (zero or
 *                                                overflowing size) or Q9K_ARENA_ERR_MEMFUL
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_arena_alloc(Q9K_Arena *arena, size_t *size, void **block)
{
    Q9K_ArenaBlock *previous = NULL;
    Q9K_ArenaBlock *current;
    Q9K_ArenaBlock *best = NULL;
    Q9K_ArenaBlock *best_previous = NULL;
    size_t need;

    if (arena == NULL || size == NULL || block == NULL)
        return Q9K_ARENA_ERR_PARAM;
    need = q9k_arena_round_up(*size);
    if (need == 0U)
        return Q9K_ARENA_ERR_PARAM;

    /* Remember the last (highest) block that is large enough. */
    for (current = arena->free_list; current != NULL; current = current->next) {
        if (current->size >= need) {
            best = current;
            best_previous = previous;
        }
        previous = current;
    }
    if (best == NULL)
        return Q9K_ARENA_ERR_MEMFUL;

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
    return Q9K_ARENA_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_arena_free
 * Description:  Returns a block to the arena and merges it with adjacent free blocks.
 * Parameter:    Q9K_Arena *arena                 arena control block
 *               void *block                      block address returned by q9k_arena_alloc
 *               size_t size                      block size (rounded up like on allocation)
 * Return:       uint32_t                         Q9K_ARENA_OK, Q9K_ARENA_ERR_PARAM or
 *                                                Q9K_ARENA_ERR_BPADDR (misaligned / already free)
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_arena_free(Q9K_Arena *arena, void *block, size_t size)
{
    size_t need;
    uint32_t error;

    if (arena == NULL || block == NULL)
        return Q9K_ARENA_ERR_PARAM;
    need = q9k_arena_round_up(size);
    if (need == 0U)
        return Q9K_ARENA_ERR_PARAM;
    if (((uintptr_t)block & (Q9K_ARENA_GRANULE - 1U)) != 0U)
        return Q9K_ARENA_ERR_BPADDR;
    if (need > arena->total_size - arena->free_size)
        return Q9K_ARENA_ERR_BPADDR;

    error = q9k_arena_insert_free(arena, (uintptr_t)block, need);
    if (error == Q9K_ARENA_OK)
        arena->free_size += need;
    return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_arena_largest_free
 * Description:  Finds the size of the largest contiguous free block.
 * Parameter:    const Q9K_Arena *arena           arena control block
 * Return:       size_t                           size in bytes, 0 when empty or NULL
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API size_t q9k_arena_largest_free(const Q9K_Arena *arena)
{
    const Q9K_ArenaBlock *current;
    size_t largest = 0U;

    if (arena == NULL)
        return 0U;
    for (current = arena->free_list; current != NULL; current = current->next) {
        if (current->size > largest)
            largest = current->size;
    }
    return largest;
}

#endif /* Q9K_ARENA_C */
