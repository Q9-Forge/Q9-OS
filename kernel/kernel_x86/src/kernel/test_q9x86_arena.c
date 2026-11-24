//-------------------------------------------------------------------------------------------------
// File:         test_q9x86_arena.c
//
// Description:  Host tests for the system memory arena (q9x86_arena.c).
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

#include "q9x86_arena.h"
#include "q9x86_errno.h"

#include <assert.h>
#include <stdlib.h>

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Host test of q9x86_arena.c.
// Parameter:    void                             no parameter
// Return:       int                              0 when all checks passed
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9X_Arena arena;
    unsigned char *pool = (unsigned char *)aligned_alloc(16, 4096);
    void *a;
    void *b;
    void *c;
    size_t size;

    assert(pool != NULL);
    Q9X_ArenaInit(&arena);
    assert(Q9X_ArenaLargestFree(&arena) == 0U);

    /* Region trimming: start rounded up, end rounded down. */
    assert(Q9X_ArenaAddRegion(&arena, pool + 1, 8U) == Q9_ERR_PARAM);
    assert(Q9X_ArenaAddRegion(&arena, pool + 1, 1024U) == Q9_ERR_OK);
    assert(arena.total_size == 1008U && arena.free_size == 1008U);
    assert(Q9X_ArenaAddRegion(&arena, pool + 512, 64U) == Q9_ERR_BPADDR);

    /* Rounding and top-down allocation. */
    size = 1U;
    assert(Q9X_ArenaAlloc(&arena, &size, &a) == Q9_ERR_OK);
    assert(size == 16U && a == pool + 1008);
    size = 40U;
    assert(Q9X_ArenaAlloc(&arena, &size, &b) == Q9_ERR_OK);
    assert(size == 48U && b == pool + 960);
    size = 0U;
    assert(Q9X_ArenaAlloc(&arena, &size, &c) == Q9_ERR_PARAM);
    size = 4096U;
    assert(Q9X_ArenaAlloc(&arena, &size, &c) == Q9_ERR_MEMFUL);
    assert(arena.free_size == 1008U - 64U);

    /* Free with coalescing: hole, then merge on both sides. */
    assert(Q9X_ArenaFree(&arena, b, 40U) == Q9_ERR_OK);
    assert(Q9X_ArenaLargestFree(&arena) == 992U);
    assert(Q9X_ArenaFree(&arena, b, 40U) == Q9_ERR_BPADDR);     /* double free */
    assert(Q9X_ArenaFree(&arena, (char *)a + 1, 16U) == Q9_ERR_BPADDR);
    assert(Q9X_ArenaFree(&arena, a, 16U) == Q9_ERR_OK);
    assert(arena.free_size == 1008U);
    assert(Q9X_ArenaLargestFree(&arena) == 1008U);
    assert(arena.free_list != NULL && arena.free_list->next == NULL);

    /* Exact fit consumes the block; a second region is used afterwards. */
    size = 1008U;
    assert(Q9X_ArenaAlloc(&arena, &size, &a) == Q9_ERR_OK);
    assert(a == pool + 16 && arena.free_list == NULL);
    assert(Q9X_ArenaAddRegion(&arena, pool + 2048, 256U) == Q9_ERR_OK);
    size = 256U;
    assert(Q9X_ArenaAlloc(&arena, &size, &b) == Q9_ERR_OK);
    assert(b == pool + 2048);
    assert(Q9X_ArenaFree(&arena, a, 1008U) == Q9_ERR_OK);
    assert(Q9X_ArenaFree(&arena, b, 256U) == Q9_ERR_OK);
    assert(arena.free_size == arena.total_size);
    assert(arena.free_list->next != NULL);      /* two separate regions */

    free(pool);
    return 0;
}
