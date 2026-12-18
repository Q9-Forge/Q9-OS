/* Bind the x86 PC hardware operations supplied by the Q9 system module. */
#include "../../core/boot_output.h"
#include "platform_api.h"
#include "q9k_moddir.h"
#include "q9k_sysglob.h"
#include "q9errno.h"
#include "q9k_console.h"

static Q9X86_PlatformOps operations;

/* PC PCI configuration mechanism 1, used before interrupts are enabled.
 * Read class codes on the host bus without enabling any device or issuing
 * commands to a drive. Restore the address latch for the next caller. */
#include "pci_config.h"
#include "smbios.h"
#include <cpuid.h>

static void report_controllers(void)
{
    unsigned a,b,c,d;
    if (__get_cpuid(1,&a,&b,&c,&d)) {
        unsigned rng=(c>>30)&1;
        unsigned lm=__get_cpuid(0x80000001U,&a,&b,&c,&d) && (d&(1U<<29));
        union { unsigned words[13]; char name[52]; } cpu={0};
        if (__get_cpuid_max(0x80000000U,0)>=0x80000004U) {
            for (unsigned i=0;i<3;i++) {
                unsigned *w=cpu.words+i*4;
                __cpuid(0x80000002U+i,w[0],w[1],w[2],w[3]);
            }
        }
        Q9X_KPrintf("Q9X: CPU %s long-mode %u RDRAND %u\n",cpu.name,lm,rng);
    }
    uint32_t mib = pc_installed_mib();
    if (mib) Q9X_KPrintf("Q9X: installed RAM %u MiB (SMBIOS)\n",mib);
    uint32_t saved = pci_port_read(0xcf8);
    for (unsigned device = 0; device < 32; ++device) {
        uint32_t base = device << 11;
        if ((pci_config(base) & 0xffff) == 0xffff) continue;
        unsigned functions = (pci_config(base + 12) & 0x800000) ? 8 : 1;
        for (unsigned fn = 0; fn < functions; ++fn) {
            uint32_t addr = base + (fn << 8);
            uint32_t id = pci_config(addr);
            if ((id & 0xffff) == 0xffff) continue;
            uint32_t code = pci_config(addr + 8) >> 8;
            if (code >> 8 == 0x0200) {
                Q9X_KPrintf("Q9X: Ethernet PCI 00:%02x.%u %04x:%04x BAR0 %08x cmd %04x\n",
                            device, fn, id & 0xffff, id >> 16,
                            pci_config(addr + 16), pci_config(addr + 4) & 0xffff);
                continue;
            }
            if (code >> 8 == 0x0c03) {
                Q9X_KPrintf("Q9X: USB PCI 00:%02x.%u %04x:%04x %s BAR0 %08x cmd %04x\n",
                            device, fn, id & 0xffff, id >> 16,
                            code == 0x0c0330 ? "xHCI" : code == 0x0c0320 ? "EHCI" :
                            code == 0x0c0310 ? "OHCI" : code == 0x0c0300 ? "UHCI" : "other",
                            pci_config(addr + 16), pci_config(addr + 4) & 0xffff);
                continue;
            }
            if (code >> 16 != 1) continue;
            Q9X_KPrintf("Q9X: storage PCI 00:%02x.%u %04x:%04x class %06x %s\n",
                        device, fn, id & 0xffff, id >> 16, code,
                        code == 0x010601 ? "AHCI" : code >> 8 == 0x0101 ? "IDE" :
                        code >> 8 == 0x0104 ? "RAID" : "other");
        }
    }
    pci_select(saved);
}

static int callback_in_module(uintptr_t address, const Q9X_ModDirEntry *module)
{
    uintptr_t base = (uintptr_t)module->module;
    return address >= base && address - base < module->info.size;
}

uint32_t Q9X86_PlatformBindModules(void)
{
    Q9X_ModDirEntry *kernel = 0;
    Q9X_ModDirEntry *module = 0;
    uint32_t error = Q9X_ModDirFind(&Q9X_g.moddir, "kernel", Q9X_MT_SYSTEM,
                                   &kernel);
    if (error != Q9_ERR_OK || !kernel || !kernel->info.exec_offset)
        return error != Q9_ERR_OK ? error : Q9_ERR_BMID;
    error = Q9X_ModDirLinkEntry(&Q9X_g.moddir, kernel);
    if (error != Q9_ERR_OK)
        return error;

    error = Q9X_ModDirFind(&Q9X_g.moddir, "platform", Q9X_MT_SYSTEM, &module);
    if (error != Q9_ERR_OK || !module || !module->info.exec_offset)
        return error != Q9_ERR_OK ? error : Q9_ERR_BMID;
    error = Q9X_ModDirLinkEntry(&Q9X_g.moddir, module);
    if (error != Q9_ERR_OK)
        return error;

    typedef uint32_t (*PlatformStart)(Q9X86_PlatformOps *);
    PlatformStart start = (PlatformStart)(uintptr_t)(module->module +
                                                       module->info.exec_offset);
    if (start(&operations) != 0U || operations.abi != Q9X86_PLATFORM_ABI ||
        operations.size != sizeof(operations) ||
        !callback_in_module((uintptr_t)operations.pic_init, module) ||
        !callback_in_module((uintptr_t)operations.pic_unmask, module) ||
        !callback_in_module((uintptr_t)operations.pic_eoi, module) ||
        !callback_in_module((uintptr_t)operations.pit_init, module) ||
        !callback_in_module((uintptr_t)operations.reset, module))
        return Q9_ERR_BMID;
    if (Q9_BOOT_DEBUG) report_controllers();
    return Q9_ERR_OK;
}

const Q9X86_PlatformOps *Q9X86_Platform(void)
{
    return &operations;
}

uint32_t Q9X_PlatformReset(void)
{
    operations.reset();
    return Q9_ERR_UNKSVC; /* Reset only returns on failure. */
}

void Q9X_PicInit(void)
{
    operations.pic_init();
}

void Q9X_PicUnmask(uint8_t irq)
{
    operations.pic_unmask(irq);
}

void Q9X_PicEoi(uint8_t irq)
{
    operations.pic_eoi(irq);
}

void Q9X_PitInit(uint32_t hz)
{
    operations.pit_init(hz);
}
