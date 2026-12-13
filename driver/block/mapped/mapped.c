/* RAM and memory-mapped flash share address checks and sector reads. */
#include "../common/sector.h"
_Static_assert(Q9_MAPPED_SECTORS > 0 && Q9_MAPPED_SECTORS <= UINT32_MAX / 512U,
               "mapped volume size");

struct mapping {
    struct sector_device disk;
    uint8_t *base;
};

static int transfer(void *state, uint32_t lba, void *buffer, int write)
{
    struct mapping *m = state;
    uint8_t *sector = m->base + lba * 512U;
#ifdef Q9_MAPPED_COMMIT
    extern uint32_t Q9_MAPPED_COMMIT(uint32_t, const uint8_t *);
    if (write) return -(int)Q9_MAPPED_COMMIT(lba, buffer);
#endif
    uint8_t *dst = write ? sector : buffer;
    const uint8_t *src = write ? buffer : sector;
    for (unsigned i = 0; i < 512; ++i) dst[i] = src[i];
    return 0;
}

static int64_t dispatch(void *state, uint64_t op, uintptr_t a, uintptr_t b)
{
    return sector_request(state, op, a, b, transfer);
}

int q9_mapped_bind(void *state, size_t size, const struct q9_block_config *cfg,
                   struct q9a_driver_instance *out)
{
    struct mapping *m = state;
    if (!m || size < sizeof(*m) || !cfg || !out || !cfg->port ||
        cfg->port > UINTPTR_MAX - (Q9_MAPPED_SECTORS * 512U - 1)) return -225;
#ifdef Q9_MAPPED_BASE
    if (cfg->port != Q9_MAPPED_BASE) return -225;
#endif
    m->base = (uint8_t *)cfg->port;
    m->disk.sectors = Q9_MAPPED_SECTORS;
    m->disk.read_only = !(cfg->mode & 2);
    out->data = m;
    out->entry = dispatch;
    return 0;
}
