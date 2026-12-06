/*-------------------------------------------------------------------------------------------------
 * File:         q9k_arena.h
 *
 * Description:  Portable system memory arena shared by Q9-OS kernels: address-sorted free list
 *               with 16-byte granularity (Q$SRqMem/Q$SRtMem style, where the caller tracks the
 *               block size). Requests are served from the highest fitting block (carved from its
 *               end); freed blocks are merged with adjacent free neighbours.
 *
 *               Error codes match the Q9-System interface (Q9_ERR_OK, Q9_ERR_MEMFUL,
 *               Q9_ERR_BPADDR, Q9_ERR_PARAM). Supports both external and header-only linkage
 *               (see q9k_base.h).
 * Owner:        afoe / gud
 * Version:      0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 * 26-12-06| 0.11| Derive arena error codes from q9k_errno.h                                | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_ARENA_H
#define Q9K_ARENA_H

#include "q9k_base.h"
#include "q9k_errno.h"

/* Allocation granularity in bytes (Q9-System interface). */
#define Q9K_ARENA_GRANULE    16U

/* Return codes (derived from q9k_errno.h). */
#define Q9K_ARENA_OK         Q9K_ERR_OK
#define Q9K_ARENA_ERR_MEMFUL Q9K_ERR_MEMFUL
#define Q9K_ARENA_ERR_BPADDR Q9K_ERR_BPADDR
#define Q9K_ARENA_ERR_PARAM  Q9K_ERR_PARAM

/* Header stored inside every free block. */
typedef struct Q9K_ArenaBlock {
    struct Q9K_ArenaBlock *next;    /* next free block (higher address) */
    size_t size;                    /* size of this free block in bytes */
} Q9K_ArenaBlock;

/* Arena control block. */
typedef struct Q9K_Arena {
    Q9K_ArenaBlock *free_list;      /* address-sorted list of free blocks */
    size_t total_size;              /* total bytes managed by the arena */
    size_t free_size;               /* bytes currently free */
} Q9K_Arena;

/* Round a size up to Q9K_ARENA_GRANULE; returns 0 on overflow or zero input. */
Q9K_API size_t q9k_arena_round_up(size_t size);

/* Reset an arena to the empty state. */
Q9K_API void q9k_arena_init(Q9K_Arena *arena);

/* Hand a memory region to the arena (trimmed inward to Q9K_ARENA_GRANULE). */
Q9K_API uint32_t q9k_arena_add_region(Q9K_Arena *arena, void *base, size_t size);

/* Allocate *size bytes (rounded up); writes granted size and block address on success. */
Q9K_API uint32_t q9k_arena_alloc(Q9K_Arena *arena, size_t *size, void **block);

/* Return a block to the arena and merge it with adjacent free blocks. */
Q9K_API uint32_t q9k_arena_free(Q9K_Arena *arena, void *block, size_t size);

/* Size of the largest contiguous free block (0 if empty or NULL). */
Q9K_API size_t q9k_arena_largest_free(const Q9K_Arena *arena);

#ifdef Q9K_HEADER_ONLY
#include "q9k_arena.c"
#endif

#endif /* Q9K_ARENA_H */
