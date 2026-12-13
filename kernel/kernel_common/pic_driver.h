/* Private instances for nested native-width drivers in service-block managers. */
#pragma once
#include "q9driver.h"
#include "q9k_svcnum.h"
#include "q9module_x86.h"
extern unsigned pc_kcall(void *);
static void *gp_memory(unsigned code, void *ptr, size_t size)
{
    uint32_t block[Q9X_PB_MAXSIZE / 4] = {0};
    block[0] = code | (Q9X_SVC_EDITION << 16);
    block[Q9X_PB_PARAMSIZE / 4] = sizeof(block);
    block[Q9X_MEM_PTR / 4] = (uintptr_t)ptr;
    block[Q9X_MEM_SIZE / 4] = size;
    return pc_kcall(block) ? 0 : (void *)block[Q9X_MEM_PTR / 4];
}

static void *gp_alloc(size_t size)
{
    uint8_t *p = gp_memory(Q9_SVC_SRQMEM, 0, size);
    if (p) for (size_t i = 0; i < size; ++i) p[i] = 0;
    return p;
}

static void gp_free(void *p, size_t size)
{
    gp_memory(Q9_SVC_SRTMEM, p, size);
}

static void unlink_module(Q9_ModuleHeader *module)
{
    uint32_t block[Q9X_PB_MAXSIZE / 4] = {0};
    block[0] = Q9_SVC_UNLINK | (Q9X_SVC_EDITION << 16);
    block[Q9X_PB_PARAMSIZE / 4] = sizeof(block);
    block[Q9X_UNLINK_HEAD / 4] = (uintptr_t)module;
    pc_kcall(block);
}

static Q9_ModuleHeader *link_module(const char *name, unsigned type)
{
    uint32_t block[Q9X_PB_MAXSIZE / 4] = {0};
    block[0] = Q9_SVC_LINK | (Q9X_SVC_EDITION << 16);
    block[Q9X_PB_PARAMSIZE / 4] = sizeof(block);
    block[Q9X_LINK_NAME / 4] = (uintptr_t)name;
    block[Q9X_LINK_TYLAN / 4] = type << 8;
    if (pc_kcall(block)) return 0;
    Q9_ModuleHeader *m = (void *)block[Q9X_LINK_HEAD / 4];
    if (!m) return 0;
    if (m->size <= sizeof(*m) + 4 || m->exec < sizeof(*m) || m->exec >= m->size - 4) {
        unlink_module(m);
        return 0;
    }
    return m;
}

/* Nested drivers have their own PIC instance and zero-filled static area. */
static int load_driver(const char *name, Q9_ModuleHeader **module,
                       struct q9a_driver_instance *driver)
{
    Q9_ModuleHeader *m = link_module(name, Q9_MT_DEVDRVR);
    if (!m) return -1;
    uint8_t *image = m->data >= m->size - 4 ? gp_alloc(m->data) : 0;
    if (!image) { unlink_module(m); return -1; }
    for (unsigned i = 0; i < m->size - 4; ++i)
        image[i] = ((const uint8_t *)m)[i];
    *module = m;
    driver->data = image;
    driver->entry = (q9a_driver_entry)(image + m->exec);
    return 0;
}

static void unload_driver(Q9_ModuleHeader **module, struct q9a_driver_instance *driver)
{
    if (!driver->entry) return;
    /* Quarantine the DMA arena if the host failed to halt. */
    if (!q9a_driver_call(driver, Q9D_STOP, 0, 0))
        gp_free(driver->data, (*module)->data);
    unlink_module(*module);
    driver->data = 0;
    driver->entry = 0;
    *module = 0;
}
