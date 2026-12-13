#pragma once
#include <stdint.h>
static uint32_t pci_port_read(uint16_t port)
{
    uint32_t value;
    __asm__ volatile("inl %1, %0" : "=a"(value) : "d"(port));
    return value;
}

static void pci_select(uint32_t address)
{
    __asm__ volatile("outl %0, %1" : : "a"(address), "d"((uint16_t)0xcf8));
}

static uint32_t pci_config(uint32_t address)
{
    pci_select(0x80000000U | address);
    return pci_port_read(0xcfc);
}
