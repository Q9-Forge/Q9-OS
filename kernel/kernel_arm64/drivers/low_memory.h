/* Allocate from the low end of a suitable arena block for DMA-limited devices. */
#ifndef Q9A_LOW_MEMORY_H
#define Q9A_LOW_MEMORY_H
#include "q9x86_arena.h"
#include "q9x86_errno.h"
static inline uint32_t q9a_allocate_below(Q9X_Arena *arena,size_t *size,void **block,uintptr_t limit)
{
    if(!arena || !size || !block || !*size || *size>SIZE_MAX-15) return Q9_ERR_PARAM;
    size_t need=(*size+15)&~(size_t)15;
    Q9X_ArenaBlock **link=&arena->free_list;
    while(*link) {
        Q9X_ArenaBlock *current=*link;
        uintptr_t base=(uintptr_t)current;
        if(base<limit && need<=limit-base && need<=current->size) {
            Q9X_ArenaBlock *next=current->next;
            size_t remaining=current->size-need;
            if(remaining) {
                Q9X_ArenaBlock *rest=(void *)(base+need);
                rest->size=remaining;rest->next=next;*link=rest;
            } else *link=next;
            arena->free_size-=need;*size=need;*block=current;
            return Q9_ERR_OK;
        }
        link=&current->next;
    }
    return Q9_ERR_MEMFUL;
}
#endif
