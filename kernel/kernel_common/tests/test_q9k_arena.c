/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_arena.c
 *
 * Description:  Host test of kernel_common system memory arena (q9k_arena): rounding/overflow,
 *               region alignment and overlap rejection, top-down allocation, exact-fit unlink,
 *               left/right/both-sides coalescing, fragmentation, exhaustion, double-free and
 *               misaligned free rejection, and free/largest statistics.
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

#include <stdio.h>

#include "q9k_arena.h"

#define POOL_BYTES 4096U

static unsigned int g_checks;
static unsigned int g_failures;

/*-------------------------------------------------------------------------------------------------
 * Function:     check
 * Description:  Counts one check and reports a failing one.
 * Parameter:    int condition                    non-zero if the check passed
 *               const char *what                 description
 *               int line                         source line
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void check(int condition, const char *what, int line)
{
    ++g_checks;
    if (!condition) {
        ++g_failures;
        printf("FAIL line %d: %s\n", line, what);
    }
}

#define CHECK(cond) check((cond) ? 1 : 0, #cond, __LINE__)

/*-------------------------------------------------------------------------------------------------
 * Function:     aligned_pool
 * Description:  Returns a 16-byte-aligned pointer inside raw[POOL_BYTES + 32].
 * Parameter:    uint8_t *raw                     backing array
 * Return:       uint8_t *                        16-byte-aligned start
 *-------------------------------------------------------------------------------------------------
 */
static uint8_t *aligned_pool(uint8_t *raw)
{
    uintptr_t p = ((uintptr_t)raw + (Q9K_ARENA_GRANULE - 1U))
        & ~(uintptr_t)(Q9K_ARENA_GRANULE - 1U);

    return (uint8_t *)p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_round_and_init
 * Description:  Tests q9k_arena_round_up (including overflow) and empty/NULL arena behaviour.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_round_and_init(void)
{
    Q9K_Arena arena;
    size_t max_size = ~(size_t)0;
    size_t sz;
    void *ptr = NULL;

    CHECK(q9k_arena_round_up(0U) == 0U);
    CHECK(q9k_arena_round_up(1U) == 16U);
    CHECK(q9k_arena_round_up(15U) == 16U);
    CHECK(q9k_arena_round_up(16U) == 16U);
    CHECK(q9k_arena_round_up(17U) == 32U);
    CHECK(q9k_arena_round_up(max_size) == 0U);
    CHECK(q9k_arena_round_up(max_size - 14U) == 0U);
    CHECK(q9k_arena_round_up(max_size - 15U) == max_size - 15U);

    q9k_arena_init(NULL);
    q9k_arena_init(&arena);
    CHECK(arena.free_list == NULL);
    CHECK(arena.total_size == 0U);
    CHECK(arena.free_size == 0U);
    CHECK(q9k_arena_largest_free(&arena) == 0U);
    CHECK(q9k_arena_largest_free(NULL) == 0U);

    sz = 32U;
    CHECK(q9k_arena_alloc(&arena, &sz, &ptr) == Q9K_ARENA_ERR_MEMFUL);
    CHECK(q9k_arena_alloc(NULL, &sz, &ptr) == Q9K_ARENA_ERR_PARAM);
    CHECK(q9k_arena_alloc(&arena, NULL, &ptr) == Q9K_ARENA_ERR_PARAM);
    CHECK(q9k_arena_alloc(&arena, &sz, NULL) == Q9K_ARENA_ERR_PARAM);
    sz = 0U;
    CHECK(q9k_arena_alloc(&arena, &sz, &ptr) == Q9K_ARENA_ERR_PARAM);
    sz = max_size;
    CHECK(q9k_arena_alloc(&arena, &sz, &ptr) == Q9K_ARENA_ERR_PARAM);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_regions
 * Description:  Tests region trimming, too-small regions, overlap rejection and adjacent merging.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_regions(void)
{
    uint8_t raw[POOL_BYTES + 32U];
    uint8_t *pool = aligned_pool(raw);
    Q9K_Arena arena;

    q9k_arena_init(&arena);
    CHECK(q9k_arena_add_region(NULL, pool, 64U) == Q9K_ARENA_ERR_PARAM);
    CHECK(q9k_arena_add_region(&arena, NULL, 64U) == Q9K_ARENA_ERR_PARAM);
    CHECK(q9k_arena_add_region(&arena, pool, 0U) == Q9K_ARENA_ERR_PARAM);
    CHECK(q9k_arena_add_region(&arena, pool + 1U, 30U) == Q9K_ARENA_ERR_PARAM);

    /* Unaligned region [pool+3, pool+3+60) -> trimmed to [pool+16, pool+48) = 32 bytes. */
    CHECK(q9k_arena_add_region(&arena, pool + 3U, 60U) == Q9K_ARENA_OK);
    CHECK(arena.total_size == 32U && arena.free_size == 32U);
    CHECK(q9k_arena_largest_free(&arena) == 32U);

    /* Overlapping region rejected. */
    CHECK(q9k_arena_add_region(&arena, pool + 32U, 64U) == Q9K_ARENA_ERR_BPADDR);
    CHECK(q9k_arena_add_region(&arena, pool, 32U) == Q9K_ARENA_ERR_BPADDR);

    /* Adjacent region on the right merges immediately. */
    CHECK(q9k_arena_add_region(&arena, pool + 48U, 64U) == Q9K_ARENA_OK);
    CHECK(arena.total_size == 96U && arena.free_size == 96U);
    CHECK(q9k_arena_largest_free(&arena) == 96U);

    /* Disjoint region stays separate until gap is added. */
    CHECK(q9k_arena_add_region(&arena, pool + 256U, 128U) == Q9K_ARENA_OK);
    CHECK(arena.total_size == 224U && arena.free_size == 224U);
    CHECK(q9k_arena_largest_free(&arena) == 128U);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_alloc_coalesce_and_errors
 * Description:  Tests top-down allocation, split/exact-fit, left/right/both coalescing,
 *               fragmentation, exhaustion and invalid free calls.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_alloc_coalesce_and_errors(void)
{
    uint8_t raw[POOL_BYTES + 32U];
    uint8_t *pool = aligned_pool(raw);
    Q9K_Arena arena;
    void *a = NULL;
    void *b = NULL;
    void *c = NULL;
    void *d = NULL;
    size_t sa;
    size_t sb;
    size_t sc;
    size_t sd;

    q9k_arena_init(&arena);
    CHECK(q9k_arena_add_region(&arena, pool, 256U) == Q9K_ARENA_OK);

    /* Top-down carving: first block comes from the top of the region. */
    sa = 50U; /* rounds to 64 */
    CHECK(q9k_arena_alloc(&arena, &sa, &a) == Q9K_ARENA_OK);
    CHECK(sa == 64U && a == pool + 192U);
    sb = 64U;
    CHECK(q9k_arena_alloc(&arena, &sb, &b) == Q9K_ARENA_OK);
    CHECK(sb == 64U && b == pool + 128U);
    sc = 64U;
    CHECK(q9k_arena_alloc(&arena, &sc, &c) == Q9K_ARENA_OK);
    CHECK(sc == 64U && c == pool + 64U);
    sd = 64U;
    CHECK(q9k_arena_alloc(&arena, &sd, &d) == Q9K_ARENA_OK);
    CHECK(sd == 64U && d == pool);

    /* Arena is now completely exhausted. */
    CHECK(arena.free_size == 0U && arena.free_list == NULL);
    CHECK(q9k_arena_largest_free(&arena) == 0U);
    CHECK(q9k_arena_alloc(&arena, &sa, &a) == Q9K_ARENA_ERR_MEMFUL);

    /* Invalid frees: NULL, zero, overflow, misaligned, oversized. */
    CHECK(q9k_arena_free(NULL, a, 64U) == Q9K_ARENA_ERR_PARAM);
    CHECK(q9k_arena_free(&arena, NULL, 64U) == Q9K_ARENA_ERR_PARAM);
    CHECK(q9k_arena_free(&arena, a, 0U) == Q9K_ARENA_ERR_PARAM);
    CHECK(q9k_arena_free(&arena, a, ~(size_t)0) == Q9K_ARENA_ERR_PARAM);
    CHECK(q9k_arena_free(&arena, (uint8_t *)a + 4U, 64U) == Q9K_ARENA_ERR_BPADDR);
    CHECK(q9k_arena_free(&arena, a, 512U) == Q9K_ARENA_ERR_BPADDR);

    /* Free d (lowest) and b (middle-high) -> fragmented (two 64-byte holes). */
    CHECK(q9k_arena_free(&arena, d, 64U) == Q9K_ARENA_OK);
    CHECK(q9k_arena_free(&arena, b, 64U) == Q9K_ARENA_OK);
    CHECK(arena.free_size == 128U && q9k_arena_largest_free(&arena) == 64U);

    /* Double free and partial overlap rejected. */
    CHECK(q9k_arena_free(&arena, b, 64U) == Q9K_ARENA_ERR_BPADDR);
    CHECK(q9k_arena_free(&arena, (uint8_t *)d + 32U, 64U) == Q9K_ARENA_ERR_BPADDR);

    /* Request larger than any single fragment fails despite enough total free bytes. */
    sa = 96U;
    CHECK(q9k_arena_alloc(&arena, &sa, &a) == Q9K_ARENA_ERR_MEMFUL);

    /* Free c (between d and b): coalesces on BOTH sides -> 192 bytes contiguous! */
    CHECK(q9k_arena_free(&arena, c, 64U) == Q9K_ARENA_OK);
    CHECK(arena.free_size == 192U && q9k_arena_largest_free(&arena) == 192U);

    /* Free a (top, unrounded size 50 -> 64): coalesces on the left -> full 256 bytes! */
    CHECK(q9k_arena_free(&arena, pool + 192U, 50U) == Q9K_ARENA_OK);
    CHECK(arena.free_size == 256U && arena.total_size == 256U);
    CHECK(q9k_arena_largest_free(&arena) == 256U);
    CHECK(arena.free_list != NULL && arena.free_list->next == NULL);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     main
 * Description:  Runs every test group.
 * Parameter:    void                             no parameter
 * Return:       int                              0 if every check passed, else 1
 *-------------------------------------------------------------------------------------------------
 */
int main(void)
{
    test_round_and_init();
    test_regions();
    test_alloc_coalesce_and_errors();
    printf("kernel_common arena (%s): %u/%u checks passed\n",
           Q9K_MODE_HEADER_ONLY ? "header-only" : "external", g_checks - g_failures, g_checks);
    return g_failures == 0U ? 0 : 1;
}
