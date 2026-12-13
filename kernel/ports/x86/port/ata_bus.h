/* PC primary and secondary task-file ports. */
#include "port_io.h"
typedef struct { uint16_t port, control; } ata_bus;

static int ata_configure(ata_bus *bus, uintptr_t port)
{
    if (!port) port = 0x1f0;
    if (port != 0x1f0 && port != 0x170) return -225;
    bus->port = port;
    bus->control = port + 0x206;
    outb(bus->control, 2); /* Poll transfers with device interrupts disabled. */
    return 0;
}

static uint8_t ata_get(const ata_bus *bus, unsigned reg) { return inb(bus->port + reg); }
static void ata_put(const ata_bus *bus, unsigned reg, uint8_t v) { outb(bus->port + reg, v); }
static uint16_t ata_input(const ata_bus *bus) { return inw(bus->port); }
static void ata_output(const ata_bus *bus, uint16_t value) { outw(bus->port, value); }
static uint8_t ata_alt_status(const ata_bus *bus) { return inb(bus->control); }
