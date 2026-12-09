//-------------------------------------------------------------------------------------------------
// File:         q9x86_initmod.h
//
// Description:  Reader for the Q9 "init" configuration module (portable, host-testable).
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

#ifndef Q9X86_INITMOD_H
#define Q9X86_INITMOD_H

#include "q9x86_module.h"

/* Name of the configuration module. */
#define Q9X_INIT_MODULE_NAME "init"

/*
 * Configuration read from the init module. Strings point into the module
 * image; a field the module leaves empty is an empty string, never NULL.
 */
typedef struct {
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
} Q9X_InitConfig;

/* Decode the configuration of a validated init module. */
uint32_t Q9X_InitParse(const uint8_t *module, const Q9X_ModuleInfo *info,
                       Q9X_InitConfig *config);

#endif /* Q9X86_INITMOD_H */
