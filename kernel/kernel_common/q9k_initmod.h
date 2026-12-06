/*-------------------------------------------------------------------------------------------------
 * File:         q9k_initmod.h
 *
 * Description:  Portable reader for the little-endian Q9-System "init" configuration module
 *               shared by kernel_x86 and kernel_arm64. Supports both external and header-only
 *               linkage (see q9k_base.h).
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_INITMOD_H
#define Q9K_INITMOD_H

#include "q9k_module.h"

/* Standard name of the configuration module. */
#define Q9K_INIT_MODULE_NAME "init"

/* Configuration decoded from the init module. String pointers point into the module image;
 * omitted fields are empty strings, never NULL. */
typedef struct Q9K_InitConfig {
    const char *install_name;   /* installation name */
    const char *revision;       /* OS level/revision string */
    const char *sysgo;          /* name of the first process module */
    const char *sysgo_params;   /* parameter string of the first process */
    const char *system_device;  /* default device name */
    const char *console;        /* console device name */
    const char *extensions;     /* customization module names */
    const char *ticker;         /* tick driver module name */
    const char *rtclock;        /* real time clock module name */
    const char *ioman;          /* I/O manager module name */
    const char *preio;          /* modules started before the I/O manager */
    uint16_t procs;             /* process table entries */
    uint16_t paths;             /* path table entries */
    uint16_t events;            /* event table entries */
    uint16_t ticks_per_second;  /* clock ticks per second */
    uint16_t slice;             /* ticks per time slice */
    uint16_t system_priority;   /* priority of the first process */
    uint16_t min_priority;      /* minimum executable priority */
    uint16_t max_age;           /* maximum natural process age */
    uint16_t services;          /* system call dispatch table entries */
    uint16_t cpu_flags;         /* system specific flags */
    uint16_t max_signals;       /* signals a process can have pending */
    uint8_t compat;             /* compatibility flags */
} Q9K_InitConfig;

/* Decode the configuration record of a validated init module. */
Q9K_API uint32_t q9k_initmod_parse(const uint8_t *module,
                                   const Q9K_ModuleInfo *info,
                                   Q9K_InitConfig *config);

#ifdef Q9K_HEADER_ONLY
#include "q9k_initmod.c"
#endif

#endif /* Q9K_INITMOD_H */
