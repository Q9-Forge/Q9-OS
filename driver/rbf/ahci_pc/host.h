/* PC PCI discovery and coherent DMA for both Q9Boot and rbahci. */
#pragma once
#include "pci_config.h"
#include "../../block/ahci/ahci.h"

static void *controller(void)
{
    uint32_t saved = pci_port_read(0xcf8), bar = 0;
    for (unsigned slot = 0; slot < 32 && !bar; ++slot) {
        unsigned base = slot<<11;
        if ((pci_config(base) & 0xffff) == 0xffff) continue;
        unsigned count = pci_config(base+12) & 0x800000 ? 8 : 1;
        for (unsigned fn = 0; fn < count; ++fn) {
            unsigned addr = base + (fn<<8);
            if (pci_config(addr+8)>>8 != 0x010601) continue;
            uint32_t value = pci_config(addr+0x24);
            if (!value || (value & 15) || value > 0xffffe000U) continue;
            uint16_t cmd = pci_config(addr+4);
            if (!(cmd & 2)) continue;
            if (!(cmd & 4))
                __asm__ volatile("outw %0,%1" :: "a"((uint16_t)(cmd|4)), "d"((uint16_t)0xcfc));
            bar = value;
            break;
        }
    }
    pci_select(saved);
    return (void *)bar;
}

static uint32_t mmio_read(void *base, unsigned reg)
{
    return ((volatile uint32_t *)base)[reg/4];
}

static void mmio_write(void *base, unsigned reg, uint32_t value)
{
    ((volatile uint32_t *)base)[reg/4] = value;
}

static void sync_dma(void *base, void *data, int to_device)
{
    (void)base; (void)data; (void)to_device;
    __asm__ volatile("" ::: "memory");
}

static void delay(void *base, unsigned us)
{
    (void)base;
    while (us--) {
        uint8_t ignored;
        __asm__ volatile("inb $0x80, %0" : "=a"(ignored));
    }
}
static int pc_ahci_host(struct ahci *disk, unsigned port, void *dma)
{
    void *base = controller();
    if (!base || !(mmio_read(base, 12) & (1U << port))) return -1;
    disk->unit = port;
    disk->host = (struct ahci_host){base, mmio_read, mmio_write, sync_dma, delay,
                                    dma, (uintptr_t)dma};
    return 0;
}
