//-------------------------------------------------------------------------------------------------
// File:         q9ata_x86.c
//
// Description:  x86 IDE/ATA PIO LBA28 block driver (module "rbata"): reads and writes 512-byte
//               sectors on primary/secondary IDE ports (default 0x1F0, master/slave).
//               Position-independent code without global variables.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 2)                           | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rbfdrv.h"

typedef struct { uint16_t port, control; } ata_bus;
typedef struct {
    Q9_RbfDrvDispatch dispatch;
    ata_bus bus;
    uint32_t sectors;
    uint8_t drive;
} Q9ATAX_State;
_Static_assert(sizeof(Q9ATAX_State) <= 64, "rbata module storage");

#pragma GCC visibility push(hidden)

static uint8_t inb(uint16_t port)
{
    uint8_t v;
    __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static void outb(uint16_t port, uint8_t v)
{
    __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(port));
}

static uint16_t inw(uint16_t port)
{
    uint16_t v;
    __asm__ volatile("inw %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static void outw(uint16_t port, uint16_t v)
{
    __asm__ volatile("outw %0, %1" : : "a"(v), "Nd"(port));
}

static uint8_t ata_get(const ata_bus *bus, unsigned reg) { return inb(bus->port + reg); }
static void ata_put(const ata_bus *bus, unsigned reg, uint8_t v) { outb(bus->port + reg, v); }
static uint16_t ata_input(const ata_bus *bus) { return inw(bus->port); }
static void ata_output(const ata_bus *bus, uint16_t v) { outw(bus->port, v); }
static uint8_t ata_alt_status(const ata_bus *bus) { return inb(bus->control); }
#include "../common/pio.h"

uint32_t q9atax_init(void *drv_globals, Q9_DevList *dev)
{
    Q9ATAX_State *st = drv_globals;
    uintptr_t port = (uintptr_t)dev->port;
    if (!port) port = 0x1f0;
    if ((port != 0x1f0 && port != 0x170) || dev->unit > 1) return 225;
    st->bus.port = port;
    st->bus.control = port + 0x206;
    st->drive = dev->unit;
    outb(st->bus.control, 2); /* Polled PIO, disable device IRQ. */
    st->sectors = ata_identify(&st->bus, st->drive);
    return st->sectors ? 0 : 246;
}

uint32_t q9atax_term(void *drv_globals, Q9_DevList *dev)
{
    (void)dev;
    ((Q9ATAX_State *)drv_globals)->sectors = 0;
    return 0;
}

uint32_t q9atax_read_sec(void *drv_globals, Q9_DevList *dev, uint32_t lba, uint8_t *buf)
{
    const Q9ATAX_State *st = drv_globals;
    (void)dev;
    return ata_transfer(&st->bus, st->drive, st->sectors, lba, buf, 0) ? 0 : 244;
}

uint32_t q9atax_write_sec(void *drv_globals, Q9_DevList *dev, uint32_t lba, const uint8_t *buf)
{
    const Q9ATAX_State *st = drv_globals;
    if (!(dev->mode & 2)) return 242;
    return ata_transfer(&st->bus, st->drive, st->sectors, lba, 0, buf) ? 0 : 245;
}

#pragma GCC visibility pop
