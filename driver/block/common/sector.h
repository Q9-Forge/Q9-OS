/* Synchronous 512-byte devices. Each backend completes durable writes
 * before returning, so a subsequent sync has no outstanding work. */
#ifndef Q9_SECTOR_H
#define Q9_SECTOR_H
#include "q9block.h"

struct sector_device {
    uint32_t sectors, read_only;
};

static inline int64_t sector_request(struct sector_device *disk, uint64_t op,
                                     uintptr_t a, uintptr_t b,
                                     int (*transfer)(void *, uint32_t, void *, int))
{
    if (op == Q9D_STOP) {
        disk->sectors = 0;
        return 0;
    }
    if (!disk->sectors) return -246;
    if (op == Q9D_BLOCK_SYNC || op == Q9D_PROBE) return 0;
    if (op == Q9D_BLOCK_INFO && a && b == sizeof(struct q9a_block_info)) {
        struct q9a_block_info *info = (void *)a;
        info->sectors = disk->sectors;
        info->sector_size = 512;
        info->read_only = disk->read_only;
        return 0;
    }
    if ((op != Q9D_BLOCK_READ && op != Q9D_BLOCK_WRITE) || !a ||
        b != sizeof(struct q9a_block_read)) return -225;
    const struct q9a_block_read *request = (const void *)a;
    if (!request->buffer || request->sector >= disk->sectors) return -225;
    if (op == Q9D_BLOCK_WRITE && disk->read_only) return -242;
    return transfer(disk, (uint32_t)request->sector, request->buffer, op == Q9D_BLOCK_WRITE);
}
#endif
