/* PCI mechanism 1, identity-mapped coherent DMA on the PC. */
#include "q9x86_svcnum.h"
#include "host.h"
#include "q9rbfdrv.h"
#include "../../block/ahci/ahci.c"

struct state {
    Q9_RawDispatch ops;
    struct ahci disk;
    void *allocation;
    unsigned users;
};
_Static_assert(sizeof(struct state) <= 256, "rbahci module storage");
extern unsigned ahci_kcall(void *);

static void *memory(void *old)
{
    uint32_t b[Q9X_PB_MAXSIZE/4] = {0};
    b[0] = (old ? Q9_SVC_SRTMEM : Q9_SVC_SRQMEM) | (Q9X_SVC_EDITION << 16);
    b[Q9X_PB_PARAMSIZE/4] = sizeof(b);
    b[Q9X_MEM_PTR/4] = (uintptr_t)old;
    b[Q9X_MEM_SIZE/4] = AHCI_BYTES + 1023;
    return ahci_kcall(b) ? 0 : (void *)b[Q9X_MEM_PTR/4];
}

static uint32_t detach(void *state, Q9_DevList *dev)
{
    struct state *s = state;
    if (dev->unit>=32) s->disk.slice.count=0;
    if (s->users && --s->users) return 0;
    if (ahci_stop(&s->disk)) return 247; /* Keep DMA memory pinned. */
    if (s->allocation) memory(s->allocation);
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
    s->allocation = memory(0);
    if (!s->allocation) return 207;
    uintptr_t addr = ((uintptr_t)s->allocation + 1023) & ~1023U;
    if (pc_ahci_host(&s->disk, port, (void *)addr)) {
        memory(s->allocation);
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

uint32_t q9_ahci_init(Q9_RawDispatch *ops)
{
    ops->base.magic = Q9_RAWDRV_MAGIC;
    ops->base.init = attach;
    ops->base.term = detach;
    ops->status = status;
    ops->volume = volume;
    return 0;
}
