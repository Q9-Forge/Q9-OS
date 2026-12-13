/* Identity-mapped xHCI DMA arena. The platform selects coherent storage and
 * its exclusive bus address limit (zero for the full pointer range). Keep the bitmap outside DMA memory. */
#pragma once
#include <stdint.h>
#include <stddef.h>

#define Q9_DMA_UNIT 64U
struct q9_dma_pool {
    uint8_t *base, *used;
    size_t bytes;
    uint64_t limit;
};

static inline void *q9_dma_allocate(struct q9_dma_pool pool, size_t size,
                                    size_t alignment, uint64_t *address)
{
    if (!size || size > pool.bytes || !alignment || (alignment & (alignment-1)))
        return 0;
    size_t count = (size + Q9_DMA_UNIT-1) / Q9_DMA_UNIT;
    for (size_t i = 0; i <= pool.bytes/Q9_DMA_UNIT - count; ++i) {
        uintptr_t p = (uintptr_t)(pool.base + i * Q9_DMA_UNIT);
        if (p & (alignment-1)) continue;
        size_t j = 0;
        while (j < count && !pool.used[i+j]) ++j;
        if (j < count) { i += j; continue; }
        if (pool.limit && (p >= pool.limit || size > pool.limit-p)) return 0;
        for (j = 0; j < count; ++j) pool.used[i+j] = 1;
        *address = p;
        return (void *)p;
    }
    return 0;
}

static inline void q9_dma_release(struct q9_dma_pool pool, void *ptr, size_t size)
{
    uintptr_t off = (uintptr_t)ptr - (uintptr_t)pool.base;
    if (off % Q9_DMA_UNIT || off >= pool.bytes || size > pool.bytes - off) return;
    for (size_t i = 0; i < size; i += Q9_DMA_UNIT)
        pool.used[(off+i)/Q9_DMA_UNIT] = 0;
}
