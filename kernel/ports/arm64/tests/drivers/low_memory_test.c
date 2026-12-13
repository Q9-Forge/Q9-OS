#include <assert.h>
#include <stdio.h>
#include "drivers/low_memory.h"
static unsigned char memory[16384] __attribute__((aligned(4096)));
int main(void)
{
    Q9X_Arena arena;void *low=0,*high=0;size_t n=256;
    Q9X_ArenaInit(&arena);assert(!Q9X_ArenaAddRegion(&arena,memory,sizeof(memory)));
    assert(!Q9X_ArenaAlloc(&arena,&n,&high));assert((uintptr_t)high>(uintptr_t)memory+8192);
    size_t available=arena.free_size,small=33;
    assert(!q9a_allocate_below(&arena,&small,&low,(uintptr_t)memory+4096));
    assert(low==memory && small==48 && arena.free_size==available-48);
    assert(!Q9X_ArenaFree(&arena,low,small));assert(!Q9X_ArenaFree(&arena,high,n));
    assert(arena.free_size==sizeof(memory) && Q9X_ArenaLargestFree(&arena)==sizeof(memory));
    small=4097;low=0;assert(q9a_allocate_below(&arena,&small,&low,(uintptr_t)memory+4096)==Q9_ERR_MEMFUL);
    assert(!low && arena.free_size==sizeof(memory));
    small=4096;assert(!q9a_allocate_below(&arena,&small,&low,(uintptr_t)memory+4096));assert(low==memory);
    assert(!Q9X_ArenaFree(&arena,low,small));
    small=sizeof(memory);assert(!q9a_allocate_below(&arena,&small,&low,(uintptr_t)memory+sizeof(memory)));
    assert(!arena.free_list && !arena.free_size);assert(!Q9X_ArenaFree(&arena,low,small));
    small=SIZE_MAX;assert(q9a_allocate_below(&arena,&small,&low,UINTPTR_MAX)==Q9_ERR_PARAM);
    puts("DMA allocation: high-memory default, bounded low allocation, limits, exact fit, rounding and free/coalescing passed");
}
