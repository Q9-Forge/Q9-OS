/* Xtensa implementation of the shared 32-bit CPU interface. */
#ifndef Q9X86_PORT_H
#define Q9X86_PORT_H
#include "../kernel_common/q9x86_port_api.h"
#include "../kernel_common/boot_memory.h"
#include "cpu.h"
#include "../kernel_common/q9x86_console.h"
#include "../kernel_common/q9x86_errno.h"
#include "../kernel_common/boot_memory.h"
static inline void Q9X_PlatformBanner(void)
{ Q9X_KPrintf("\nQ9-OS/ESP32\n"); }
static inline uint32_t Q9X_PlatformBindModules(void)
{
    uint32_t error=Q9E_BindPlatform();
    return error==Q9_ERR_OK ? Q9E_BindKernel() : error;
}
#endif
