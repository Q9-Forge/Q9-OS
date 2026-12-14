#pragma once
#include "q9k_sysglob.h"
#include "q9driver.h"
extern int zero_property(volatile uint32_t *);
static inline int bind_driver(const char *name, struct q9a_driver_instance *driver)
{
    if (driver->entry) return 0;
    uint32_t pc;
    uint32_t error = Q9X_ModuleInstantiate(name, Q9X_MT_DRIVER, &pc, &driver->data);
    if (!error) driver->entry = (q9a_driver_entry)pc;
    return error;
}
