/* Raw disk and selected Q9 partition share one controller instance. */
#include "q9rbfdrv.h"
#pragma GCC visibility push(hidden)
#include "ahci_host.h"
#include "ahci_memory.h"

struct state {
    Q9_RawDispatch ops;
    struct ahci disk;
    void *allocation;
    unsigned users;
};
_Static_assert(sizeof(struct state) <= Q9_BLOCK_BYTES, "rbahci module storage");

static uint32_t detach(void *state, Q9_DevList *dev)
{
    struct state *s = state;
    if (dev->unit>=32) s->disk.slice.count=0;
    if (s->users && --s->users) return 0;
    if (ahci_stop(&s->disk)) return 247; /* Keep DMA memory pinned. */
    if (s->allocation) dma_memory(s->allocation);
    s->allocation = 0;
    return 0;
}

static uint32_t attach(void *state, Q9_DevList *dev)
{
    struct state *s = state;
    unsigned port=dev->unit & 31;
    if (dev->unit>=64) return 246;
    if (s->users) {
        if (port!=s->disk.unit || !s->disk.ready) return 246;
        if (dev->unit>=32 && (s->disk.slice.count || ahci_select_q9(&s->disk))) return 249;
        ++s->users;
        return 0;
    }
    s->allocation = dma_memory(0);
    if (!s->allocation) return 207;
    uintptr_t addr = ((uintptr_t)s->allocation + 1023) & ~(uintptr_t)1023;
    if (bind_ahci_host(&s->disk, port, (void *)addr)) {
        dma_memory(s->allocation);
        s->allocation = 0;
        return 246;
    }
    int error = ahci_start(&s->disk);
    if (!error) {
        s->users=1;
        if (dev->unit<32 || !ahci_select_q9(&s->disk)) return 0;
        detach(state,dev);
        return 249;
    }
    detach(state, dev);
    return error == AHCI_ABSENT ? 246 : 247;
}

static uint32_t status(void *state, uint16_t code, void *param)
{
    struct ahci *d = &((struct state *)state)->disk;
    if (code == Q9_SS_MEDIA) {
        for (unsigned i = 0; i < sizeof(d->media); ++i)
            ((uint8_t *)param)[i] = ((uint8_t *)&d->media)[i];
        return 0;
    }
    if (code != Q9_SS_SECTOR) return 208;
    struct q9_sector *r = param;
    return ahci_read(d, r->lba, r->data) ? 244 : 0;
}

static uint32_t volume(void *state, struct q9a_driver_instance *inst, struct q9_volume_id *id)
{
    struct ahci *d=&((struct state *)state)->disk;
    if (!d->ready || !d->slice.count) return 249;
    inst->data=d;
    inst->entry=ahci_driver;
    for (unsigned i=0;i<16;i++) id->guid[i]=d->slice.guid[i];
    return 0;
}

uint32_t q9_block_init(Q9_RawDispatch *ops)
{
    ops->base.magic = Q9_RAWDRV_MAGIC;
    ops->base.init = attach;
    ops->base.term = detach;
    ops->status = status;
    ops->volume = volume;
    return 0;
}

#pragma GCC visibility pop
