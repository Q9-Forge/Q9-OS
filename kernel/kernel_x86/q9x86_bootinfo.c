/* Kernel consumes a loader-prepared map; no firmware parsing or fallback. */
#include "q9x86_boot.h"
#include "q9x86_sysglob.h"
#include "q9x86_errno.h"
#include "../kernel_common/boot_arena.h"
uint32_t Q9X_BootInfoInit(uint32_t signature,uint32_t address)
{
    const struct q9x_boot_handoff *h=(const void *)(uintptr_t)address;
    uint32_t i,error;
    if(signature!=Q9X_LOADER_MAGIC || !h || h->range_count>Q9X_CFG_BOOT_RANGES ||
       !q9_boot_memory_valid(&h->memory,0,0xfffffff0U,16))return Q9_ERR_PARAM;
    error=q9_boot_arena_import(&Q9X_g.arena,&h->memory,16);
    if(error)return error;
#ifdef Q9_ARCH_XTENSA
    extern uint32_t Q9E_CodeMemoryInit(const struct q9_boot_memory *);
    error=Q9E_CodeMemoryInit(&h->memory);
    if(error)return error;
#endif
    Q9X_g.total_ram=Q9X_g.arena.total_size;
    Q9X_g.boot_range_count=h->range_count;
    for(i=0;i<h->range_count;i++) {
        Q9X_g.boot_ranges[i].base=(const void *)(uintptr_t)h->ranges[i].base;
        Q9X_g.boot_ranges[i].size=h->ranges[i].size;
    }
    return Q9X_g.arena.free_size?Q9_ERR_OK:Q9_ERR_NORAM;
}
