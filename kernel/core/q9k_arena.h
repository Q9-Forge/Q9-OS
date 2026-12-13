//-------------------------------------------------------------------------------------------------
// File:         q9k_arena.h
//
// Description:  System memory arena: address-sorted free list with 16-byte granularity
//               (Q$SRqMem/Q$SRtMem style, the caller keeps the block size).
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

#ifndef Q9X86_ARENA_H
#define Q9X86_ARENA_H

#include <stddef.h>
#include <stdint.h>

/* Allocation granularity: 16 bytes (Q9 interface). */
#define Q9X_ARENA_GRANULE 16U

size_t Q9X_ArenaRound(size_t size);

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
