/* Boot-time Pi memory discovery. Never probe the firmware or PCIe ranges
 * from the shared arena or the architecture-independent window manager. */
#ifndef Q9_PI_BOOT_MEMORY_H
#define Q9_PI_BOOT_MEMORY_H
#include "../../../../core/fdt/memory.h"
extern int q9_pi_memory_reservations(struct q9_memory_map *);
#ifdef Q9A_IDENTITY_MMU
extern int q9_pi_mmu_reservations(struct q9_memory_map *);
#endif
static inline int q9_pi_boot_memory(const void *tree,struct q9_memory_map *map)
{
    if (!q9_memory_parse(tree,256*1024,map)) return 0;
#ifdef Q9A_IDENTITY_MMU
    if (!q9_pi_mmu_reservations(map)) return 0;
#else
    if (!q9_pi_memory_reservations(map)) return 0;
#endif
    return q9_memory_exclude(map,0,Q9A_RESERVED_END) &&
           q9_memory_exclude(map,0xfc000000,UINT64_MAX-0xfc000000);
}
#endif
