/* Exercise the production compatibility adapter and two mapped test volumes. */
#include <assert.h>
#include <string.h>
#define Q9_BLOCK_BYTES 256
#define Q9_BLOCK_UNITS 2
#define Q9_BLOCK_BIND test_bind
#include "../../common/block_adapter.c"
#define Q9_MAPPED_SECTORS 2
#include "../mapped.c"

static uint8_t media[2][1024];
static unsigned starts[2];
int test_bind(void *state, size_t n, const struct q9_block_config *cfg,
              struct q9a_driver_instance *out)
{
    struct q9_block_config local = *cfg;
    local.port = (uintptr_t)media[cfg->unit];
    ++starts[cfg->unit];
    return q9_mapped_bind(state, n, &local, out);
}

int main(void)
{
    struct binding b = {0};
    Q9_DevList ro = {.mode = 1}, rw = {.mode = 3}, other = {.unit = 1, .mode = 3};
    Q9_DevList invalid = {.unit = 2};
    uint8_t buf[512] = {0x42};
    assert(!q9_block_init(&b.ops) && b.ops.magic == Q9_RBFDRV_MAGIC);
    assert(b.ops.init(&b, &invalid) == 225);
    assert(!b.ops.init(&b, &ro) && !b.ops.init(&b, &rw) && !b.ops.init(&b, &other));
    assert(starts[0] == 1 && starts[1] == 1);
    assert(b.ops.write_sec(&b, &ro, 1, buf) == 242);
    assert(!b.ops.write_sec(&b, &rw, 1, buf));
    assert(media[0][512] == 0x42 && !media[1][512]);
    assert(!b.ops.term(&b, &rw));
    assert(!b.ops.read_sec(&b, &other, 1, buf) && !buf[0]);
    assert(!b.ops.read_sec(&b, &ro, 1, buf) && buf[0] == 0x42);
    assert(b.ops.read_sec(&b, &ro, 2, buf) == 225);
    assert(!b.ops.term(&b, &ro) && b.ops.read_sec(&b, &ro, 0, buf) == 246);
    assert(!b.ops.write_sec(&b, &other, 0, buf) && !b.ops.term(&b, &other));
    assert(!b.ops.init(&b, &rw) && starts[0] == 2 && !b.ops.term(&b, &rw));

    struct mapping m;
    struct q9a_driver_instance d;
    struct q9_block_config cfg = {.port=UINTPTR_MAX-512, .mode=1};
    assert(q9_mapped_bind(&m, sizeof m, &cfg, &d) == -225);
    cfg.port = (uintptr_t)media[0];
    assert(!q9_mapped_bind(&m, sizeof m, &cfg, &d));
    struct q9a_block_info info;
    assert(!q9a_driver_call(&d, Q9D_BLOCK_INFO, (uintptr_t)&info, sizeof info));
    assert(info.read_only && info.sectors == 2 && info.sector_size == 512);
    struct q9a_block_read req = {UINT64_C(1)<<32, buf};
    assert(q9a_driver_call(&d, Q9D_BLOCK_READ, (uintptr_t)&req, sizeof req) == -225);
    req.sector = 0;
    assert(q9a_driver_call(&d, Q9D_BLOCK_WRITE, (uintptr_t)&req, sizeof req) == -242);
    assert(!q9a_driver_call(&d, Q9D_BLOCK_SYNC, 0, 0));
    assert(!q9a_driver_call(&d, Q9D_STOP, 0, 0));
    assert(q9a_driver_call(&d, Q9D_BLOCK_READ, (uintptr_t)&req, sizeof req) == -246);
}
