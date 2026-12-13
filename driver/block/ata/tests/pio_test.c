/* A task-file mock. No physical controller or media is accessed. */
#include <assert.h>
#include <stdint.h>
#include <string.h>

struct registers {
    uint8_t reg[8], status, command, fault_on;
    uint16_t id[256], sector[256];
    unsigned access, index, flushes;
};
typedef struct registers *ata_bus;
static uint8_t ata_get(const ata_bus *, unsigned);
static void ata_put(const ata_bus *, unsigned, uint8_t);
static uint8_t ata_alt_status(const ata_bus *);
static uint16_t ata_input(const ata_bus *);
static void ata_output(const ata_bus *, uint16_t);
#include "../common/pio.h"

static uint8_t ata_get(const ata_bus *bus, unsigned reg)
{
    assert(reg == ATA_STATUS);
    ++(*bus)->access;
    return (*bus)->status;
}
static uint8_t ata_alt_status(const ata_bus *bus)
{
    return (*bus)->status;
}
static void ata_put(const ata_bus *bus, unsigned reg, uint8_t value)
{
    struct registers *r = *bus;
    ++r->access;
    r->reg[reg] = value;
    if (reg != ATA_COMMAND) return;
    r->index = 0;
    r->command = value;
    if (value == ATA_FLUSH) ++r->flushes;
    r->status = value == r->fault_on ? ATA_ERROR : value == ATA_FLUSH ? 0x40 : 0x48;
}
static uint16_t ata_input(const ata_bus *bus)
{
    struct registers *r = *bus;
    assert(r->index < 256 && (r->status & ATA_DRQ));
    uint16_t word = (r->command == ATA_IDENTIFY ? r->id : r->sector)[r->index++];
    if (r->index == 256) r->status = 0x40;
    return word;
}
static void ata_output(const ata_bus *bus, uint16_t word)
{
    struct registers *r = *bus;
    assert(r->index < 256 && r->command == ATA_WRITE && (r->status & ATA_DRQ));
    r->sector[r->index++] = word;
    if (r->index == 256) r->status = 0x40;
}
int main(void)
{
    struct registers r = {0};
    ata_bus bus = &r;
    assert(!ata_identify(&bus,0));
    r.status = 0xff;
    assert(!ata_identify(&bus,0));
    r.status = 0x40;
    r.id[60] = 4096;
    assert(!ata_identify(&bus,0)); /* CHS only */
    r.id[49] = 0x200;
    assert(ata_identify(&bus,0) == 4096);
    r.id[106] = 0x5000;
    r.id[117] = 2048;
    assert(!ata_identify(&bus,0)); /* 4 KiB logical sectors */
    r.id[106] = 0;
    r.id[61] = 0xffff;
    assert(ata_identify(&bus,0) == 0x10000000);
    uint8_t data[512], copy[512];
    for (unsigned i = 0; i < sizeof(data); ++i) data[i] = (uint8_t)i;
    unsigned before = r.access;
    assert(!ata_transfer(&bus,0,4096,4096,0,data));
    assert(!ata_transfer(&bus,0,UINT32_MAX,0x10000000,0,data));
    assert(!ata_transfer(&bus,2,4096,0,copy,0));
    assert(r.access == before);
    assert(ata_transfer(&bus,1,0x10000000,0xabcdef0,0,data));
    assert(r.reg[ATA_SELECT] == 0xfa && r.reg[ATA_LBA0] == 0xf0);
    assert(r.reg[ATA_LBA1] == 0xde && r.reg[ATA_LBA2] == 0xbc && r.flushes == 1);
    assert(ata_transfer(&bus,1,0x10000000,0xabcdef0,copy,0));
    assert(!memcmp(data,copy,sizeof(data)));
    r.fault_on = ATA_FLUSH;
    assert(!ata_transfer(&bus,0,4096,1,0,data));
    r.fault_on = ATA_READ;
    assert(!ata_transfer(&bus,0,4096,1,copy,0));
    return 0;
}
