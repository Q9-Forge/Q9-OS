/* x86 implementation of the shared 32-bit CPU interface. */
#ifndef Q9_PORT_H
#define Q9_PORT_H
#include "q9x86_cpu.h"
#include "q9k_console.h"
#include "q9k_config.h"
#include "q9errno.h"
#include "../platform_api.h"
#include "boot_memory.h"
static inline uint32_t Q9X_PortMemoryInit(const struct q9_boot_memory *memory)
{ (void)memory; return Q9_ERR_OK; }
#ifdef Q9X_ETHERNET
void q9_pc_ethernet_start(void);
#define Q9X_PORT_AFTER_IO q9_pc_ethernet_start
#endif
#define Q9_PORT_MPU 80386U
#define Q9_PORT_NAME "x86"
static inline void Q9X_PlatformBanner(void)
{ Q9X_KPrintf("\nQ9-OS " Q9_PORT_NAME " kernel %s (edition %u)\n",
              Q9X_KERNEL_VERSION, Q9X_KERNEL_EDITION); }
static inline uint32_t Q9X_PlatformBindModules(void)
{ return Q9X86_PlatformBindModules(); }
/* After init_processes: nothing to bind; the kernel module is linked in BindModules. */
static inline uint32_t Q9X_PlatformBindSystem(void)
{ return Q9_ERR_OK; }
#endif
