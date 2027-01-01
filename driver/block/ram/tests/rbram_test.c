/* RAM disk driver: size, limits, contents and the lazy allocation. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../../include/q9errno.h"
#include "../../../../include/q9driver.h"

#define SECTORS (Q9_RAM_DISK_MIB * 2048U)

extern int64_t q9a_driver_dispatch(void *, uint64_t, uintptr_t, uintptr_t);
static unsigned allocations, refuse = 1;

static void *provide(size_t size)
{
    assert(size == (size_t)SECTORS * 512U);
    if (refuse) return 0;
    ++allocations;
    return calloc(1, size);
}

static int64_t sector(uint64_t op, uint64_t lba, void *buffer)
{
    struct q9a_block_read r = {lba, buffer};
    return q9a_driver_dispatch(0, op, (uintptr_t)&r, sizeof(r));
}

int main(void)
{
    struct q9a_driver_services services = {.abi = Q9A_DRIVER_ABI};
    struct q9a_block_info info;
    unsigned char a[512], b[512];

    memset(a, 0x5a, sizeof(a));
    assert(sector(Q9D_BLOCK_READ, 0, b) == -(int)Q9_ERR_NOTRDY);
    assert(q9a_driver_dispatch(0, Q9D_START, (uintptr_t)&services, 0) == -(int)Q9_ERR_PARAM);
    services.allocate = provide;
    assert(!q9a_driver_dispatch(0, Q9D_START, (uintptr_t)&services, 0));
    assert(sector(Q9D_BLOCK_READ, 0, b) == -(int)Q9_ERR_MEMFUL);     /* no memory: retried later */
    refuse = 0;
    assert(!q9a_driver_dispatch(0, Q9D_BLOCK_INFO, (uintptr_t)&info, sizeof(info)));
    assert(info.sectors == SECTORS && info.sector_size == 512 && !info.read_only);
    assert(!sector(Q9D_BLOCK_READ, SECTORS - 1, b) && !b[0] && !b[511]);
    assert(!sector(Q9D_BLOCK_WRITE, SECTORS - 1, a) && !sector(Q9D_BLOCK_WRITE, 0, a));
    assert(!sector(Q9D_BLOCK_READ, SECTORS - 1, b) && !memcmp(a, b, sizeof(a)));
    assert(!sector(Q9D_BLOCK_READ, 1, b) && !b[0]);
    assert(sector(Q9D_BLOCK_WRITE, SECTORS, a) < 0 && sector(Q9D_BLOCK_READ, UINT64_MAX, b) < 0);
    assert(!q9a_driver_dispatch(0, Q9D_BLOCK_SYNC, 0, 0) && !q9a_driver_dispatch(0, Q9D_STOP, 0, 0));
    assert(!sector(Q9D_BLOCK_READ, 0, b) && !memcmp(a, b, sizeof(a)));       /* a stop keeps the contents */
    assert(allocations == 1);
    puts("RAM disk driver: all checks passed");
    return 0;
}
