/*
 * File:        q9x86_config.h
 * Description: Build-time configuration of the Q9-OS x86 kernel.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 */

#ifndef Q9X86_CONFIG_H
#define Q9X86_CONFIG_H

#define Q9X_KERNEL_VERSION   "0.1.0"
#define Q9X_KERNEL_EDITION   1U

#define Q9X_CFG_TICK_HZ      100U      /* clock ticks per second (10 ms) */
#define Q9X_CFG_SLICE_TICKS  2U        /* ticks per time slice */
#define Q9X_CFG_NPROC        64U       /* process table size */
#define Q9X_CFG_NMODULES     128U      /* module directory size */
#define Q9X_CFG_MIN_STACK    2048U     /* smallest process stack in bytes */
#define Q9X_CFG_PRIORITY     128U      /* default process priority */
#define Q9X_CFG_STARTUP      "sysgo"   /* first process module */
#define Q9X_CFG_BOOT_RANGES  8U        /* max. boot module ranges */

#endif /* Q9X86_CONFIG_H */
