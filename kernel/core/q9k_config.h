//-------------------------------------------------------------------------------------------------
// File:         q9k_config.h
//
// Description:  Build-time configuration of the shared 32-bit Q9 kernel.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_CONFIG_H
#define Q9X86_CONFIG_H

#define Q9X_KERNEL_VERSION   "0.1.0"
#define Q9X_KERNEL_EDITION   1U

#define Q9X_CFG_TICK_HZ      100U      /* clock ticks per second (10 ms) */
#define Q9X_CFG_SLICE_TICKS  2U        /* ticks per time slice */
#ifndef Q9X_CFG_NPROC
#define Q9X_CFG_NPROC        64U       /* process table size */
#endif
#ifndef Q9X_CFG_NMODULES
#define Q9X_CFG_NMODULES     128U      /* module directory size */
#endif
/* Per-user-process system stack. Deep file manager calls such as SPF
 * need the full default. Smaller profiles may set a measured budget. */
#ifndef Q9X_CFG_KSTACK_SIZE
#define Q9X_CFG_KSTACK_SIZE  0x4000U
#endif
#define Q9X_CFG_MIN_STACK    2048U     /* smallest process stack in bytes */
#define Q9X_CFG_PRIORITY     128U      /* default process priority */
#define Q9X_CFG_STARTUP      "sysgo"   /* first process module */
#define Q9X_CFG_BOOT_RANGES  64U       /* maximum boot module ranges */
#ifndef Q9X_CFG_VALIDATE_NATIVE_ADDRESS
#define Q9X_CFG_VALIDATE_NATIVE_ADDRESS 0U
#endif
#ifndef Q9X_CFG_QUIET_BOOT
#include "boot_output.h"
#define Q9X_CFG_QUIET_BOOT (!Q9_BOOT_DEBUG)
#endif

#endif /* Q9X86_CONFIG_H */
