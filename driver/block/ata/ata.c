/* ATA task-file device. The target supplies the register bus. */
#include "../common/sector.h"
#include "ata_bus.h"
#include "pio.h"

struct ata_device {
    struct sector_device disk;
    ata_bus bus;
    uint8_t drive;
};

static int transfer(void *state, uint32_t lba, void *buffer, int write)
{
    struct ata_device *d = state;
    if (ata_transfer(&d->bus, d->drive, d->disk.sectors, lba,
                     write ? 0 : buffer, write ? buffer : 0)) return 0;
    return write ? -245 : -244;
}

static int64_t dispatch(void *state, uint64_t op, uintptr_t a, uintptr_t b)
{
    return sector_request(state, op, a, b, transfer);
}

int q9_ata_bind(void *state, size_t size, const struct q9_block_config *cfg,
                struct q9a_driver_instance *out)
{
    struct ata_device *d = state;
    if (!d || size < sizeof(*d) || !cfg || !out || cfg->unit > 1) return -225;
    int error = ata_configure(&d->bus, cfg->port);
    if (error) return error;
    d->drive = cfg->unit;
    d->disk.read_only = !(cfg->mode & 2);
    d->disk.sectors = ata_identify(&d->bus, d->drive);
    if (!d->disk.sectors) return -246;
    out->data = d;
    out->entry = dispatch;
    return 0;
}
