/* Bind the x86 PC hardware operations supplied by the Q9 system module. */
#include "platform_api.h"
#include "q9k_moddir.h"
#include "q9k_sysglob.h"
#include "q9errno.h"

static Q9X86_PlatformOps operations;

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
        !callback_in_module((uintptr_t)operations.pit_init, module))
        return Q9_ERR_BMID;
    return Q9_ERR_OK;
}

const Q9X86_PlatformOps *Q9X86_Platform(void)
{
    return &operations;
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
