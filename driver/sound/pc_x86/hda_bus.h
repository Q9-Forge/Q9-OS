/* Firmware-assigned PCI BARs and cache-coherent identity-mapped DMA. */
#pragma once
#include "pci_config.h"
struct hda_bus { unsigned pci, saved; uintptr_t base; };
static uintptr_t bus_address(const volatile void *p) { return (uintptr_t)p; }
static void command_reg(unsigned pci,unsigned v)
{
    pci_select(0x80000000u | pci | 4);
    __asm__ volatile("outw %0,%1" :: "a"((uint16_t)v),"d"((uint16_t)0xcfc):"memory");
}
/* Search firmware-configured secondary buses as well as the chipset.
 * Discrete display adapters often expose audio on function one. */
static unsigned controllers(struct hda_bus *list,unsigned capacity)
{
    unsigned count=0, last=0;
    for (unsigned pci=0; (pci>>16)<=last; pci+=256) {
        unsigned type=pci_config(pci+8)>>16;
        if (type==0x0604) {
            unsigned sub=pci_config(pci+24)>>16&255;
            if (sub>last && sub<255) last=sub;
        }
        if (type!=0x0403) continue;
        unsigned bar=pci_config(pci+16);
        if ((bar&1) || !(bar&~15u) || ((bar&4) && pci_config(pci+20))) continue;
        list[count++]=(struct hda_bus){pci,pci_config(pci+4)&65535,bar&~15u};
        if (count==capacity) break;
    }
    return count;
}
static void enable_controller(struct hda_bus *bus)
{
    command_reg(bus->pci,bus->saved|6);
}
static void release_controller(struct hda_bus *bus,int halted)
{
    command_reg(bus->pci,halted ? bus->saved : bus->saved&~4u);
}
