/* Import loader-owned RAM into the allocator shared by x86, ARM64 and ESP32.
 * Call only for an empty arena, after platform-specific reservation checks. */
#ifndef Q9_BOOT_ARENA_H
#define Q9_BOOT_ARENA_H
#include "boot_memory.h"
#include "../kernel_x86/q9x86_arena.h"
#include "../kernel_x86/q9x86_errno.h"
Q9_BOOT_FN uint32_t q9_boot_arena_import_caps(Q9X_Arena *arena,
    const struct q9_boot_memory *memory, unsigned long alignment, unsigned long capability)
{
    uint64_t limit = UINTPTR_MAX;
    unsigned long i, count;
    if (!arena || arena->total_size || alignment < Q9X_ARENA_GRANULE ||
        !q9_boot_memory_valid(memory, (unsigned long)(limit >> 32),
                              (unsigned long)(limit & UINT32_MAX), alignment))
        return Q9_ERR_PARAM;
    count = q9_boot_u32(memory->bytes + 8);
    /* Reject an unusable address before writing any free-list headers. */
    for (i = 0; i < count; ++i) {
        const unsigned char *p = memory->bytes + 16 + i * 24;
        if ((q9_boot_u32(p + 16) & capability) &&
            q9_boot_u32(p + 20) == Q9_BOOT_RAM_FREE &&
            !q9_boot_u32(p) && !q9_boot_u32(p + 4)) return Q9_ERR_PARAM;
    }
    for (i = 0; i < count; ++i) {
        const unsigned char *p = memory->bytes + 16 + i * 24;
        uint64_t base, length;
        uint32_t error;
        if (!(q9_boot_u32(p + 16) & capability) ||
            q9_boot_u32(p + 20) != Q9_BOOT_RAM_FREE) continue;
        base = ((uint64_t)q9_boot_u32(p) << 32) | q9_boot_u32(p + 4);
        length = ((uint64_t)q9_boot_u32(p + 8) << 32) | q9_boot_u32(p + 12);
        error = Q9X_ArenaAddRegion(arena, (void *)(uintptr_t)base, (size_t)length);
        if (error) return error;
    }
    return arena->free_size ? Q9_ERR_OK : Q9_ERR_NORAM;
}
Q9_BOOT_FN uint32_t q9_boot_arena_import(Q9X_Arena *arena,
    const struct q9_boot_memory *memory, unsigned long alignment)
{ return q9_boot_arena_import_caps(arena,memory,alignment,Q9_BOOT_RAM_BYTE); }
#endif
