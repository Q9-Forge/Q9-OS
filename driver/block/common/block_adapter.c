/* IOMan shares driver storage by port. Keep units independent, and stop a
 * unit only after the last descriptor using it has detached. */
#include "q9block.h"
#include "q9rbfdrv.h"
#ifndef Q9_BLOCK_UNITS
#define Q9_BLOCK_UNITS 1
#endif

extern int Q9_BLOCK_BIND(void *, size_t, const struct q9_block_config *,
                         struct q9a_driver_instance *);
struct unit {
    struct q9a_driver_instance device;
    uint32_t users;
    _Alignas(uintptr_t) unsigned char storage[16];
};
struct binding {
    Q9_RbfDrvDispatch ops;
    struct unit units[Q9_BLOCK_UNITS];
};
_Static_assert(sizeof(struct binding) <= Q9_BLOCK_BYTES, "block driver storage");

static struct unit *lookup(void *state, Q9_DevList *dev)
{
    struct binding *s = state;
    return dev->unit < Q9_BLOCK_UNITS ? &s->units[dev->unit] : 0;
}

static uint32_t attach(void *state, Q9_DevList *dev)
{
    struct unit *u = lookup(state, dev);
    if (!u) return 225;
    if (!u->users) {
        /* Descriptor access is checked on every write. A read-only alias
         * may attach before a writable descriptor for the same device. */
        struct q9_block_config cfg = {(uintptr_t)dev->port, dev->unit, 3};
        int error = Q9_BLOCK_BIND(u->storage, sizeof u->storage, &cfg, &u->device);
        if (error) return -error;
    }
    ++u->users;
    return 0;
}

static uint32_t detach(void *state, Q9_DevList *dev)
{
    struct unit *u = lookup(state, dev);
    if (!u || !u->users) return 225;
    if (--u->users) return 0;
    return -q9a_driver_call(&u->device, Q9D_STOP, 0, 0);
}

static uint32_t sector(void *state, Q9_DevList *dev, unsigned op, uint32_t lba, void *data)
{
    struct unit *u = lookup(state, dev);
    if (!u || !u->users) return 246;
    struct q9a_block_read request = {lba, data};
    return -q9a_driver_call(&u->device, op, (uintptr_t)&request, sizeof request);
}

static uint32_t read_sector(void *state, Q9_DevList *dev, uint32_t lba, uint8_t *out)
{
    return sector(state, dev, Q9D_BLOCK_READ, lba, out);
}

static uint32_t write_sector(void *state, Q9_DevList *dev, uint32_t lba, const uint8_t *in)
{
    if (!(dev->mode & 2)) return 242;
    return sector(state, dev, Q9D_BLOCK_WRITE, lba, (void *)in);
}

uint32_t q9_block_init(Q9_RbfDrvDispatch *ops)
{
    ops->magic = Q9_RBFDRV_MAGIC;
    ops->init = attach;
    ops->term = detach;
    ops->read_sec = read_sector;
    ops->write_sec = write_sector;
    return 0;
}
