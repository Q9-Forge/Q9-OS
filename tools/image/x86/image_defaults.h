/* Default x86 image settings. Per-device overrides come from the build. */
#include "../../../include/q9boot_devices.h"
#ifndef Q9_INIT_CPU
#define Q9_INIT_CPU 80386
#define Q9_INIT_PROCS 48
#define Q9_INIT_NAME "Q9-OS x86 pure Q9 system"
#define Q9_INIT_REV "Q9-OS/x86 V0.1"
#endif
#ifndef Q9_TERM_PORT
#define Q9_TERM_PORT 0x3F8
#define Q9_TERM_DRIVER "sc16550"
#endif
#ifndef Q9_DD_PORT
#define Q9_DD_PORT 0x1f0
#define Q9_DD_DRIVER "rbata"
#endif
