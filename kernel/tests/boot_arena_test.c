#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/boot_arena.h"
static void add(struct q9_boot_memory *m, void *base, size_t size,
                unsigned long caps, unsigned long lifetime)
{
    uint64_t address = (uintptr_t)base;
    assert(q9_boot_memory_add(m, address >> 32, address & UINT32_MAX,
                             0, size, caps, lifetime));
}
int main(void)
{
    unsigned char *pool = aligned_alloc(4096, 5 * 4096);
    struct q9_boot_memory m, bad;
    Q9X_Arena arena;
    void *a, *b, *failed;
    size_t size;
    unsigned long alignment;
    assert(pool);
    for (alignment = 16; alignment <= 4096; alignment *= 256) {
        memset(pool, 0xa5, 5 * 4096);
        q9_boot_memory_init(&m);
        add(&m, pool, 4096, Q9_BOOT_RAM_BYTE, Q9_BOOT_RAM_FREE);
        add(&m, pool + 4096, 4096, Q9_BOOT_RAM_EXEC, Q9_BOOT_RAM_FREE);
        add(&m, pool + 8192, 4096, Q9_BOOT_RAM_BYTE, Q9_BOOT_RAM_RECLAIMABLE);
        /* Fourth page is reserved by omission. */
        add(&m, pool + 16384, 4096, Q9_BOOT_RAM_BYTE | Q9_BOOT_RAM_DMA, Q9_BOOT_RAM_FREE);
        Q9X_ArenaInit(&arena);
        bad = m; q9_boot_put32(bad.bytes + 12, 16);
        assert(q9_boot_arena_import(&arena, &bad, alignment) == Q9_ERR_PARAM);
        assert(arena.total_size == 0 && pool[0] == 0xa5);
        bad = m; q9_boot_put32(bad.bytes + 16 + 3 * 24 + 20, 2);
        assert(q9_boot_arena_import(&arena, &bad, alignment) == Q9_ERR_PARAM);
        assert(arena.total_size == 0 && pool[0] == 0xa5);
        assert(q9_boot_arena_import(&arena, &m, alignment) == Q9_ERR_OK);
        assert(arena.total_size == 8192 && arena.free_size == 8192);
        assert(q9_boot_arena_import(&arena, &m, alignment) == Q9_ERR_PARAM);
        size = 8192;
        assert(Q9X_ArenaAlloc(&arena, &size, &failed) == Q9_ERR_MEMFUL);
        size = 4096; assert(Q9X_ArenaAlloc(&arena, &size, &a) == Q9_ERR_OK);
        size = 4096; assert(Q9X_ArenaAlloc(&arena, &size, &b) == Q9_ERR_OK);
        assert(a == pool + 16384 && b == pool && arena.free_size == 0);
        size = 16; assert(Q9X_ArenaAlloc(&arena, &size, &failed) == Q9_ERR_MEMFUL);
        memset(a, 0x33, 4096); memset(b, 0x44, 4096);
        for (size = 4096; size < 16384; ++size) assert(pool[size] == 0xa5);
        assert(Q9X_ArenaFree(&arena, a, 4096) == Q9_ERR_OK);
        assert(Q9X_ArenaFree(&arena, b, 4096) == Q9_ERR_OK);
        assert(arena.free_size == 8192 && Q9X_ArenaLargestFree(&arena) == 4096);
        Q9X_ArenaInit(&arena); q9_boot_memory_init(&m);
        add(&m, pool, 4096, Q9_BOOT_RAM_BYTE, Q9_BOOT_RAM_RECLAIMABLE);
        assert(q9_boot_arena_import(&arena, &m, alignment) == Q9_ERR_NORAM);
        assert(arena.total_size == 0);
    }
    free(pool);
    puts("PASS shared RAM import: fragmentation, exclusions, malformed maps, exhaustion and recovery");
    return 0;
}
