/*
 * File:        q9x86_sysglob.h
 * Description: Kernel system globals of the Q9-OS x86 kernel: one
 *              structure that anchors arena, module directory, process
 *              table, scheduler and system call table.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 *   2    2026-11-14  fbl   frame_override for Q$RTE.
 *   3    2026-11-15  fbl   Init module configuration.
 *   4    2026-11-15  fbl   Globals block in the Q9 layout, service
 *                          entry for system state, system module start.
 *   5    2026-11-15  fbl   Q9 process table, interrupt nesting depth,
 *                          Q9X_SvcCallSystem.
 *   6    2026-11-15  fbl   isr_depth follows the current process;
 *                          irq_depth.
 */

#ifndef Q9X86_SYSGLOB_H
#define Q9X86_SYSGLOB_H

#include <stddef.h>
#include <stdint.h>

#include "q9x86_arena.h"
#include "q9x86_config.h"
#include "q9x86_initmod.h"
#include "q9x86_moddir.h"
#include "q9x86_osglob.h"
#include "q9x86_proc.h"
#include "q9x86_syscall.h"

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
    uint8_t *os_proc_table;         /* Q9 process table (globals +0x7C) */
    uint32_t isr_depth;             /* nesting depth of Q9X_IsrDispatch of
                                       the current process */
    uint32_t irq_depth;             /* non-zero inside a hardware IRQ handler */
} Q9X_SysGlobals;

/* The one instance (q9x86_main.c). */
extern Q9X_SysGlobals Q9X_g;

/* Store a 32-bit field of the Q9 layout globals (no-op before the
 * block exists). All 32-bit fields lie at aligned offsets. */
static inline void Q9X_OsGlobalsPut32(uint32_t offset, uint32_t value)
{
    if (Q9X_g.os_globals != NULL)
        *(uint32_t *)(void *)(Q9X_g.os_globals + offset) = value;
}

/* Store a 16-bit field of the Q9 layout globals. */
static inline void Q9X_OsGlobalsPut16(uint32_t offset, uint16_t value)
{
    if (Q9X_g.os_globals != NULL)
        *(uint16_t *)(void *)(Q9X_g.os_globals + offset) = value;
}

/* Allocate zeroed system memory; NULL when the arena is exhausted. */
void *Q9X_KAlloc(size_t size);

/* Parse the Multiboot information: RAM regions and boot module ranges. */
uint32_t Q9X_BootInfoInit(uint32_t magic, uint32_t info_address);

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

/* Start the system modules named in a blank-separated list. */
void Q9X_ModuleStartList(const char *names);

/* In-kernel power-on self test; returns 0 when everything passed. */
int Q9X_SelfTest(void);

#endif /* Q9X86_SYSGLOB_H */
