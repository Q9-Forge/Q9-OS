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

#ifndef Q9K_ARENA_H
#define Q9K_ARENA_H

#include "q9k_base.h"

/* Allocation granularity in bytes (Q9-System interface). */
#define Q9K_ARENA_GRANULE    16U

/* Return codes (matching the Q9-System error numbers). */
#define Q9K_ARENA_OK         0x00U  /* no error */
#define Q9K_ARENA_ERR_MEMFUL 0xCFU  /* memory full */
#define Q9K_ARENA_ERR_BPADDR 0xD2U  /* bad address, misaligned or overlapping free memory */
#define Q9K_ARENA_ERR_PARAM  0xE1U  /* bad parameter (NULL, zero size or overflow) */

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
