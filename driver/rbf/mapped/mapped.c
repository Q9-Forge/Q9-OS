/* Memory-mapped block driver. Device descriptors supply the base address.
 * The board binds a sector count and, for nonvolatile media, a write hook. */
#include "q9rbfdrv.h"
#ifndef Q9_MAPPED_SECTORS
#error Supply Q9_MAPPED_SECTORS for this device
#endif
_Static_assert(Q9_MAPPED_SECTORS > 0 && Q9_MAPPED_SECTORS <= UINT32_MAX / Q9_RBF_SECTOR_SIZE,
               "mapped volume size");

static uint32_t init(void *state, Q9_DevList *dev)
{
    (void)state;
    uintptr_t base = (uintptr_t)dev->port;
    if (!base || base > UINTPTR_MAX - (Q9_MAPPED_SECTORS * Q9_RBF_SECTOR_SIZE - 1))
        return 225;
#ifdef Q9_MAPPED_BASE
    if (base != Q9_MAPPED_BASE) return 225;
#endif
    return 0;
}

static uint32_t term(void *state, Q9_DevList *dev)
{
    (void)state;
    (void)dev;
    return 0;
}

static uint32_t read_sec(void *state, Q9_DevList *dev, uint32_t lba, uint8_t *out)
{
    (void)state;
    if (!out || lba >= Q9_MAPPED_SECTORS) return 225;
    const uint8_t *src = (const uint8_t *)dev->port + lba * Q9_RBF_SECTOR_SIZE;
    for (unsigned i = 0; i < Q9_RBF_SECTOR_SIZE; ++i) out[i] = src[i];
    return 0;
}

static uint32_t write_sec(void *state, Q9_DevList *dev, uint32_t lba, const uint8_t *in)
{
    (void)state;
    if (!in || lba >= Q9_MAPPED_SECTORS) return 225;
#ifdef Q9_MAPPED_COMMIT
    extern uint32_t Q9_MAPPED_COMMIT(uint32_t, const uint8_t *);
    (void)dev;
    return Q9_MAPPED_COMMIT(lba,in);
#else
    uint8_t *dst = (uint8_t *)dev->port + lba * Q9_RBF_SECTOR_SIZE;
    for (unsigned i = 0; i < Q9_RBF_SECTOR_SIZE; ++i) dst[i] = in[i];
    return 0;
#endif
}

uint32_t q9_mapped_init(Q9_RbfDrvDispatch *ops)
{
    ops->magic = Q9_RBFDRV_MAGIC;
    ops->init = init;
    ops->term = term;
    ops->read_sec = read_sec;
    ops->write_sec = write_sec;
    return 0;
}
