/*
 * File:        q9x86_arena.h
 * Description: System memory arena: address-sorted free list with
 *              16-byte granularity (Q$SRqMem/Q$SRtMem style, the caller
 *              keeps the block size).
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 */

#ifndef Q9X86_ARENA_H
#define Q9X86_ARENA_H

#include <stddef.h>
#include <stdint.h>

/* Allocation granularity: 16 bytes (Q9 interface). */
#define Q9X_ARENA_GRANULE 16U

/* Header stored inside every free block. */
typedef struct Q9X_ArenaBlock {
    struct Q9X_ArenaBlock *next;   /* next free block (higher address) */
    size_t size;                   /* size of this free block in bytes */
} Q9X_ArenaBlock;

/* Arena control block. */
typedef struct {
    Q9X_ArenaBlock *free_list;     /* address-sorted list of free blocks */
    size_t total_size;             /* bytes managed by the arena */
    size_t free_size;              /* bytes currently free */
} Q9X_Arena;

/* Reset an arena to "no memory". */
void Q9X_ArenaInit(Q9X_Arena *arena);

/* Hand a memory region to the arena (trimmed to the granule inward). */
uint32_t Q9X_ArenaAddRegion(Q9X_Arena *arena, void *base, size_t size);

/* Allocate *size bytes (rounded up); returns block and the real size. */
uint32_t Q9X_ArenaAlloc(Q9X_Arena *arena, size_t *size, void **block);

/* Return a block; size must be the size passed to/returned by Alloc. */
uint32_t Q9X_ArenaFree(Q9X_Arena *arena, void *block, size_t size);

/* Size of the largest free block. */
size_t Q9X_ArenaLargestFree(const Q9X_Arena *arena);

#endif /* Q9X86_ARENA_H */
