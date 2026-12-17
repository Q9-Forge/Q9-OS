//-------------------------------------------------------------------------------------------------
// File:         q9k_sysglob.h
//
// Description:  Kernel system globals of the Q9-OS x86 kernel: one structure that anchors arena,
//               module directory, process table, scheduler and system call table.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Comments: error names instead of numbers, named offsets, wording         | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_SYSGLOB_H
#define Q9X86_SYSGLOB_H

#include <stddef.h>
#include <stdint.h>

#include "../core/q9k_arena.h"
#include "../core/q9k_config.h"
#include "../core/q9k_initmod.h"
#include "../core/q9k_moddir.h"
#include "q9k_osglob.h"
#include "q9k_proc.h"
#include "q9k_rtc.h"
#include "q9k_syscall.h"

#define Q9X_SYSGLOB_ID 0x58395121U      /* "!Q9X" marker after cold start */

/* Memory range handed over by the boot loader that may hold modules. */
typedef struct {
    const uint8_t *base;
    uint32_t size;
} Q9X_BootRange;

/* System globals (own layout; not binary compatible with Q9). */
typedef struct {
    uint32_t id;                    /* Q9X_SYSGLOB_ID once initialized */
    uint32_t total_ram;             /* usable RAM reported by the loader */
    Q9X_Arena arena;                /* system memory arena */
    Q9X_ModDir moddir;              /* module directory */
    Q9X_ProcTable procs;            /* process descriptor table */
    Q9X_Sched sched;                /* scheduler queues and tick counter */
    Q9X_SvcTable svc;               /* system call dispatch table */
    Q9X_Process *reap_pending;      /* dead process awaiting cleanup */
    void *frame_override;           /* trap frame to resume instead (Q$RTE) */
    uint32_t forks;                 /* live processes besides the system one */
    uint32_t switches;              /* number of process switches */
    uint32_t spurious_irqs;         /* IRQs without a handler */
    Q9X_BootRange boot_ranges[Q9X_CFG_BOOT_RANGES];
    uint32_t boot_range_count;
    Q9X_InitConfig init;            /* configuration in effect */
    uint8_t init_found;             /* non-zero: taken from an init module */
    uint8_t *os_globals;            /* block in the Q9 layout (FS:[0]) */
    uint8_t *os_proc_table;         /* Q9 process table (Q9X_OG_PROC_TABLE) */
    uint32_t isr_depth;             /* nesting depth of Q9X_IsrDispatch of
                                       the current process */
    uint32_t irq_depth;             /* non-zero inside a hardware IRQ handler */
    Q9X_RtcEntry rtc;              /* optional wall clock, independent of ticks */
} Q9X_SysGlobals;

/* The one instance (q9k_main.c). */
extern Q9X_SysGlobals Q9X_g;

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_OsGlobalsPut32
// Description:  Store a 32-bit field of the Q9 layout globals (no-op before the block exists). All
//               32-bit fields lie at aligned offsets.
// Parameter:    uint32_t offset                  offset
//               uint32_t value                   value
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static inline void Q9X_OsGlobalsPut32(uint32_t offset, uint32_t value)
{
    if (Q9X_g.os_globals != NULL)
        *(uint32_t *)(void *)(Q9X_g.os_globals + offset) = value;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_OsGlobalsPut16
// Description:  Store a 16-bit field of the Q9 layout globals.
// Parameter:    uint32_t offset                  offset
//               uint16_t value                   value
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static inline void Q9X_OsGlobalsPut16(uint32_t offset, uint16_t value)
{
    if (Q9X_g.os_globals != NULL)
        *(uint16_t *)(void *)(Q9X_g.os_globals + offset) = value;
}

/* Allocate zeroed system memory; NULL when the arena is exhausted. */
uint32_t Q9X_BindKernel(uintptr_t address);
void *Q9X_KAlloc(size_t size);

/* Parse the Multiboot information: RAM regions and boot module ranges. */
uint32_t Q9X_BootInfoInit(uint32_t signature, uint32_t info_address);

/* Allocate the service tables, install the kernel services and hook
 * the INT 0xFF handler. */
uint32_t Q9X_SvcInstall(void);

/* Service call from system state (target of Q9X_SysCallEntry). */
uint32_t Q9X_SvcFromSystem(uint8_t *block);

/* Release the trap handler of one trap of a process (Q$Tlink): memory,
 * module link, tables; call_term: call the handler's term routine. */
void Q9X_SvcTrapRelease(Q9X_Process *p, uint32_t trap, int call_term);

/* Service call made by the kernel itself (system table, no switch). */
uint32_t Q9X_SvcCallSystem(uint8_t *block);

/* Link a resident module and relocate its private static storage. */
uint32_t Q9X_ModuleInstantiate(const char *name, uint16_t type, uint32_t *pc, void **data);

int Q9X_ProcessOwns(Q9X_Process *, uint32_t address, uint32_t size);

/* Start the system modules named in a blank-separated list. */
void Q9X_ModuleStartList(const char *names);

/* In-kernel power-on self test; returns 0 when everything passed. */
int Q9X_SelfTest(void);

#endif /* Q9X86_SYSGLOB_H */
