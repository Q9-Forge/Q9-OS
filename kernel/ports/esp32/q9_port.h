/* Xtensa implementation of the shared 32-bit CPU interface. */
#ifndef Q9_PORT_H
#define Q9_PORT_H
#include "q9k_port_api.h"
#include "boot_memory.h"
#include "cpu.h"
#include "q9k_console.h"
#include "q9errno.h"
static inline void Q9X_PlatformBanner(void)
{ Q9X_KPrintf("\nQ9-OS/ESP32\n"); }
/* Before Q9X_PicInit: the platform module supplies the hardware operations. */
static inline uint32_t Q9X_PlatformBindModules(void)
{ return Q9E_BindPlatform(); }
/* After init_processes: the kernel module becomes the module of the system process. */
static inline uint32_t Q9X_PlatformBindSystem(void)
{ return Q9E_BindKernel(); }
#endif
