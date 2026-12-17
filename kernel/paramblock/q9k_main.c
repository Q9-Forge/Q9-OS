//-------------------------------------------------------------------------------------------------
// File:         q9k_main.c
//
// Description:  Kernel cold start of the Q9-OS x86 kernel: hardware setup, module scan, init
//               module configuration, system tables, first process and the idle loop of the system
//               process.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Comments: error names instead of numbers, named offsets, wording         | cla
// 26-12-11| 0.12| Bind the system process to its module after the process table exists     | cla
//         |     | (Q9X_PlatformBindSystem); ESP32 stopped in Q9E_BindKernel since 59af929  |
//---------+-----+--------------------------------------------------------------------------+------

#include "q9k_alarm.h"
#include "q9k_console.h"
#include "q9_port.h"
#include "q9errno.h"
#include "q9k_event.h"
#include "q9k_irqtab.h"
#include "q9k_mdnode.h"
#include "q9k_osproc.h"
#include "../core/q9k_string.h"
#include "q9k_sysglob.h"
#include "q9k_task.h"

#define MIN_PROCS       8U      /* smallest usable process table */
#define MAX_PROCS       1024U   /* largest process table we allocate */
#define MIN_TICK_HZ     20U     /* slowest rate the PIT can generate */
#define FIRST_PROCESS_PATHS 3U  /* stdin, stdout, stderr */
#define MAX_TICK_HZ     1000U   /* fastest tick rate we accept */

/* The system globals. */
Q9X_SysGlobals Q9X_g;

uint32_t Q9X_BindKernel(uintptr_t address)
{
    Q9X_ModDirEntry *entry=0;
    uint32_t error=Q9X_ModDirLink(&Q9X_g.moddir,"kernel",Q9X_MT_SYSTEM,&entry);
    if(error)return error;
    if((uintptr_t)entry->module!=address)return Q9_ERR_BMID;
    Q9X_Process *system=Q9X_g.sched.idle;
    system->module_entry=entry;
    system->name=Q9X_ModDirName(entry);
    Q9X_PbPut32(system->os_data,Q9X_PDA_MODULE,(uintptr_t)entry->module);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_KAlloc
// Description:  Allocate zero-filled system memory from the arena.
// Parameter:    size_t size                      number of bytes
// Return:       void *                           The block, or NULL when no memory is available.
//-------------------------------------------------------------------------------------------------
void *Q9X_KAlloc(size_t size)
{
    void *memory = NULL;

    if (Q9X_ArenaAlloc(&Q9X_g.arena, &size, &memory) != Q9_ERR_OK)
        return NULL;
    memset(memory, 0, size);
    return memory;
}

//-------------------------------------------------------------------------------------------------
// Function:     tick_handler
// Description:  Clock tick (IRQ0): drive sleep queue and time slicing; keep the tick and second
//               counters of the globals (Q$Time reads them), count the CPU time of the running
//               process (user or system state, kept in the descriptor) and run the alarms that are
//               due.
// Parameter:    Q9X_TrapFrame *frame             register frame
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void tick_handler(Q9X_TrapFrame *frame)
{
    uint8_t *og = Q9X_g.os_globals;
    uint8_t *desc = Q9X_g.sched.current != NULL
        ? Q9X_g.sched.current->os_desc : NULL;

    if (desc != NULL) {
        uint32_t counter = (frame->cs & 3U) != 0U
            ? Q9X_OD_USER_TICKS : Q9X_OD_SYSTEM_TICKS;

        Q9X_PbPut32(desc, counter, Q9X_PbGet32(desc, counter) + 1U);
    }
    (void)Q9X_SchedTick(&Q9X_g.sched);
    Q9X_OsGlobalsPut32(Q9X_OG_UPTIME_TICKS, Q9X_g.sched.ticks);
    if (og != NULL) {
        uint16_t left = Q9X_PbGet16(og, Q9X_OG_TICKS_LEFT);

        if (left <= 1U) {
            Q9X_OsGlobalsPut16(Q9X_OG_TICKS_LEFT,
                               Q9X_PbGet16(og, Q9X_OG_TICKS_SEC));
            Q9X_OsGlobalsPut32(Q9X_OG_SECONDS,
                               Q9X_PbGet32(og, Q9X_OG_SECONDS) + 1U);
        } else {
            Q9X_OsGlobalsPut16(Q9X_OG_TICKS_LEFT, (uint16_t)(left - 1U));
        }
    }
    Q9X_AlarmTick(frame);
#ifdef Q9X_TRACE
    {
        /* Diagnostic build: report every change of the PIC masks and,
         * every 1000 ticks, where the CPU was (finds endless loops). */
        static uint32_t last_masks = 0xFFFFFFFFU;
        uint32_t masks = ((uint32_t)Q9X_In8(0xA1U) << 8) | Q9X_In8(0x21U);

        if (masks != last_masks) {
            Q9X_KPrintf("Q9X: trace: PIC masks %04x\n", masks);
            last_masks = masks;
        }
        if (Q9X_g.sched.ticks % 1000U == 0U) {     /* heartbeat */
            Q9X_KPrintf("Q9X: trace: tick %u process %u eip %08x\n",
                        Q9X_g.sched.ticks, Q9X_g.sched.current->id,
                        frame->eip);
            /* Idle: show who waits for what (finds deadlocks). */
            if (Q9X_g.sched.current == Q9X_g.sched.idle) {
                uint32_t i;

                for (i = 0U; i < Q9X_g.procs.capacity; ++i) {
                    const Q9X_Process *p = &Q9X_g.procs.slots[i];

                    if (p->state == Q9X_PROC_FREE || p == Q9X_g.sched.idle)
                        continue;
                    Q9X_KPrintf("Q9X: trace:   process %u (%s) state %u "
                                "last service %u signals %u mask %u\n",
                                p->id, p->name, p->state,
                                p->os_desc != NULL
                                    ? Q9X_PbGet32(p->os_desc, Q9X_OD_LAST_SVC)
                                    : 0U,
                                p->signal_count, p->sig_mask);
                }
            }
        }
    }
#endif
}

//-------------------------------------------------------------------------------------------------
// Function:     init_os_globals
// Description:  Allocate the globals block in the Q9 layout, make FS:[0] report its address and
//               give the hook pointers harmless default targets.
// Parameter:    void                             no parameter
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_MEMFUL.
//-------------------------------------------------------------------------------------------------
static uint32_t init_os_globals(void)
{
    Q9X_g.os_globals = Q9X_KAlloc(Q9X_OG_SIZE);
    if (Q9X_g.os_globals == NULL)
        return Q9_ERR_MEMFUL;
    Q9X_GdtSetSysGlobals((uint32_t)Q9X_g.os_globals);

    Q9X_OsGlobalsPut32(Q9X_OG_MIN_BLOCK, Q9X_ARENA_GRANULE);
    Q9X_OsGlobalsPut32(Q9X_OG_MIN_ALIGN, Q9X_ARENA_GRANULE);
    Q9X_OsGlobalsPut32(Q9X_OG_HOOK_BOOT, (uint32_t)Q9X_HookNop);
    Q9X_OsGlobalsPut32(Q9X_OG_HOOK_SETREGS, (uint32_t)Q9X_HookUnknown);
    Q9X_OsGlobalsPut32(Q9X_OG_HOOK_MAP, (uint32_t)Q9X_HookNop);
    Q9X_OsGlobalsPut32(Q9X_OG_HOOK_UNMAP, (uint32_t)Q9X_HookNop);
    Q9X_OsGlobalsPut32(Q9X_OG_HOOK_MMU_SW, (uint32_t)Q9X_HookNop);
    Q9X_OsGlobalsPut32(Q9X_OG_HOOK_MMU_REL, (uint32_t)Q9X_HookNop);
    Q9X_OsGlobalsPut32(Q9X_OG_HOOK_ACCESS, (uint32_t)Q9X_HookUnknown);
    Q9X_OsGlobalsPut32(Q9X_OG_HOOK_FLUSH, (uint32_t)Q9X_HookNop);
    Q9X_OsGlobalsPut32(Q9X_OG_HOOK_A98, (uint32_t)Q9X_HookNop);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     scan_modules
// Description:  Allocate the module directory and search all boot ranges for modules.
// Parameter:    void                             no parameter
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_MEMFUL.
//-------------------------------------------------------------------------------------------------
static uint32_t scan_modules(void)
{
    Q9X_ModDirEntry *modules =
        Q9X_KAlloc(Q9X_CFG_NMODULES * sizeof(Q9X_ModDirEntry));
    uint32_t i;

    if (modules == NULL)
        return Q9_ERR_MEMFUL;
    Q9X_ModDirInit(&Q9X_g.moddir, modules, Q9X_CFG_NMODULES);
    if (Q9X_MdNodeInit() != Q9_ERR_OK)       /* nodes in the Q9 layout */
        return Q9_ERR_MEMFUL;
    for (i = 0U; i < Q9X_g.boot_range_count; ++i)
        (void)Q9X_ModDirScan(&Q9X_g.moddir, Q9X_g.boot_ranges[i].base,
                             Q9X_g.boot_ranges[i].size);

    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     load_configuration
// Description:  Take the system configuration from the init module. Without a usable init module
//               the built-in defaults of q9k_config.h apply (the Q9 system needs one). Values
//               the kernel cannot work with are clamped.
// Parameter:    void                             no parameter
// Return:       void                             Nothing; Q9X_g.init and Q9X_g.init_found are set.
//-------------------------------------------------------------------------------------------------
static void load_configuration(void)
{
    Q9X_InitConfig *config = &Q9X_g.init;
    Q9X_InitConfig parsed;
    Q9X_ModDirEntry *entry = NULL;

    /* Built-in defaults. */
    memset(config, 0, sizeof(*config));
    config->install_name = config->revision = config->sysgo_params = "";
    config->system_device = config->console = config->extensions = "";
    config->ticker = config->rtclock = config->ioman = config->preio = "";
    config->sysgo = Q9X_CFG_STARTUP;
    config->procs = (uint16_t)Q9X_CFG_NPROC;
    config->ticks_per_second = (uint16_t)Q9X_CFG_TICK_HZ;
    config->slice = (uint16_t)Q9X_CFG_SLICE_TICKS;
    config->system_priority = (uint16_t)Q9X_CFG_PRIORITY;
    config->services = (uint16_t)Q9X_SVC_COUNT;

    if (Q9X_ModDirFind(&Q9X_g.moddir, Q9X_INIT_MODULE_NAME, Q9X_MT_SYSTEM,
                       &entry) == Q9_ERR_OK &&
        Q9X_InitParse(entry->module, &entry->info, &parsed) == Q9_ERR_OK) {
        *config = parsed;               /* only a complete record is used */
        Q9X_g.init_found = 1U;
        Q9X_OsGlobalsPut32(Q9X_OG_INIT_MODULE, (uint32_t)entry->module);
#if !Q9X_CFG_QUIET_BOOT
        Q9X_KPrintf("Q9X: init module: %s, %s\n", config->install_name,
                    config->revision);
#endif
    } else {
#if !Q9X_CFG_QUIET_BOOT
        Q9X_KPrintf("Q9X: no usable init module, using built-in defaults\n");
#endif
    }

    /* Clamp to what this kernel supports. */
    if (config->procs < MIN_PROCS)
        config->procs = (uint16_t)MIN_PROCS;
    if (config->procs > MAX_PROCS)
        config->procs = (uint16_t)MAX_PROCS;
    if (config->ticks_per_second < MIN_TICK_HZ)
        config->ticks_per_second = (uint16_t)MIN_TICK_HZ;
    if (config->ticks_per_second > MAX_TICK_HZ)
        config->ticks_per_second = (uint16_t)MAX_TICK_HZ;
    if (config->slice == 0U)
        config->slice = 1U;
    if (config->system_priority == 0U)
        config->system_priority = (uint16_t)Q9X_CFG_PRIORITY;
    /* The dispatch tables have a fixed size (the Q9 minimum). */
    config->services = (uint16_t)Q9X_SVC_COUNT;
    if (config->sysgo[0] == '\0')
        config->sysgo = Q9X_CFG_STARTUP;
    Q9X_OsGlobalsPut16(Q9X_OG_NUM_SERVICES, config->services);
    Q9X_OsGlobalsPut16(Q9X_OG_TICKS_SEC, config->ticks_per_second);
    Q9X_OsGlobalsPut16(Q9X_OG_TICKS_LEFT, config->ticks_per_second);
    Q9X_OsGlobalsPut16(Q9X_OG_SLICE, config->slice);
    Q9X_OsGlobalsPut16(Q9X_OG_MAX_AGE, config->max_age);
    Q9X_OsGlobalsPut16(Q9X_OG_MIN_PRIORITY, config->min_priority);
    Q9X_OsGlobalsPut16(Q9X_OG_MAX_SIGNALS, config->max_signals);
#if !Q9X_CFG_QUIET_BOOT
    Q9X_KPrintf("Q9X: config: %u processes, %u ticks/s, slice %u, "
                "%u services, first process '%s'\n",
                config->procs, config->ticks_per_second, config->slice,
                config->services, config->sysgo);
#endif
}

//-------------------------------------------------------------------------------------------------
// Function:     report_services
// Description:  Log how many service codes are installed for user-state and for system-state
//               callers (kernel services plus those registered by system modules with Q$Ssvc).
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void report_services(void)
{
    uint32_t user = 0U;
    uint32_t system = 0U;
    uint32_t i;

    for (i = 0U; i < Q9X_g.svc.count; ++i) {
        if (Q9X_g.svc.user[i].routine != 0U)
            ++user;
        if (Q9X_g.svc.system[i].routine != 0U)
            ++system;
    }
#if !Q9X_CFG_QUIET_BOOT
    Q9X_KPrintf("Q9X: services installed: %u user state, %u system state\n",
                user, system);
#endif
}

//-------------------------------------------------------------------------------------------------
// Function:     init_processes
// Description:  Allocate the process table and create the system process.
// Parameter:    void                             no parameter
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_MEMFUL or Q9_ERR_PRCFUL.
//-------------------------------------------------------------------------------------------------
static uint32_t init_processes(void)
{
    uint32_t count = Q9X_g.init.procs;
    Q9X_Process *processes = Q9X_KAlloc((size_t)count * sizeof(Q9X_Process));
    uint32_t error;

    /* Q9 process table: slot count, then one descriptor per ID. */
    Q9X_g.os_proc_table = Q9X_KAlloc(4U * ((size_t)count + 1U));
    if (processes == NULL || Q9X_g.os_proc_table == NULL)
        return Q9_ERR_MEMFUL;
    Q9X_PbPut32(Q9X_g.os_proc_table, 0U, count);
    Q9X_OsGlobalsPut32(Q9X_OG_PROC_TABLE, (uint32_t)Q9X_g.os_proc_table);

    Q9X_ProcTableInit(&Q9X_g.procs, processes, (uint16_t)count);
    error = Q9X_TaskInit();
    if (error == Q9_ERR_OK) {
        Q9X_g.sched.slice_ticks = Q9X_g.init.slice;
        Q9X_g.sched.slice_left = Q9X_g.init.slice;
        Q9X_g.sched.max_age = Q9X_g.init.max_age;
        Q9X_g.sched.min_priority = Q9X_g.init.min_priority;
        Q9X_OsGlobalsPut32(Q9X_OG_SYS_PROC, (uint32_t)Q9X_g.sched.idle->os_desc);
        Q9X_OsGlobalsPut32(Q9X_OG_CUR_PROC, (uint32_t)Q9X_g.sched.idle->os_desc);
    }
    return error;
}

//-------------------------------------------------------------------------------------------------
// Bind the optional real-time clock before process creation, so process
// timestamps and the system clock start on the same time base.
static void init_rtc(const char *name)
{
    Q9X_ModDirEntry *module = NULL;
    uint32_t seconds = 0;
    if (!name || !*name)
        return;
    if (Q9X_ModDirLink(&Q9X_g.moddir, name, Q9X_MT_SYSTEM, &module) == Q9_ERR_OK) {
        uint32_t off = module->info.exec_offset;
        if ((module->info.attributes & Q9X_MA_SUPSTAT) &&
            off >= Q9X_MODULE_HEADER_SIZE + 4 && off < module->info.size - 4 &&
            Q9X_PbGet32(module->module, off - 4) == Q9X_RTC_SIGNATURE) {
            Q9X_g.rtc = (Q9X_RtcEntry)(uintptr_t)(module->module + off);
            if (Q9X_g.rtc(Q9X_RTC_READ, &seconds) == Q9_ERR_OK) {
                Q9X_OsGlobalsPut32(Q9X_OG_SECONDS, seconds);
                return;
            }
            // Keep the binding so a subsequent Q$Stime can repair invalid time.
        } else {
            (void)Q9X_ModDirUnlink(&Q9X_g.moddir, module);
        }
    }
    Q9X_KPrintf("Q9X: clock %s unavailable, using software time\n", name);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_KernelMain
// Description:  Kernel cold start, called from _start on the boot stack with interrupts disabled.
//               Ends in the idle loop of the system process.
// Parameter:    uint32_t signature               Multiboot loader signature (EAX at entry)
//               uint32_t info_address            Multiboot information address (EBX at entry)
// Return:       void                             Never.
//-------------------------------------------------------------------------------------------------
void Q9X_KernelMain(uint32_t signature, uint32_t info_address)
{
    const Q9X_InitConfig *config = &Q9X_g.init;
    uint16_t pid = 0U;
    uint32_t error;
    size_t free_at_start;
    int announced = 0;

    /* Step 1: console and CPU tables. */
    Q9X_ConsoleInit();
    Q9X_PlatformBanner();
    Q9X_GdtInit();
    Q9X_TrapInit();

    /* Step 2: memory, modules, configuration, process table. */
    Q9X_ArenaInit(&Q9X_g.arena);
    if (Q9X_BootInfoInit(signature, info_address) != Q9_ERR_OK)
        Q9X_Panic("no usable boot information / memory", 0);
    if (init_os_globals() != Q9_ERR_OK || scan_modules() != Q9_ERR_OK)
        Q9X_Panic("cannot allocate globals or module directory", 0);
    if (Q9X_PlatformBindModules() != Q9_ERR_OK)
        Q9X_Panic("required platform module missing or invalid", 0);
#ifdef Q9X_TEST_EXIT
    Q9X_KPrintf("Q9X: %u module(s) in directory\n", Q9X_g.moddir.count);
#endif
    Q9X_PicInit();
    load_configuration();
    init_rtc(config->rtclock);
    if (init_processes() != Q9_ERR_OK)
        Q9X_Panic("cannot allocate the process table", 0);
    /* The hardware operations are bound before Q9X_PicInit; what belongs to the system process
     * can only be bound once init_processes has created it. */
    if (Q9X_PlatformBindSystem() != Q9_ERR_OK)
        Q9X_Panic("kernel module missing or invalid", 0);
    Q9X_g.id = Q9X_SYSGLOB_ID;
#if !Q9X_CFG_QUIET_BOOT
    Q9X_KPrintf("Q9X: memory: %u KiB RAM, %u KiB free in arena\n",
                Q9X_g.total_ram / 1024U,
                (uint32_t)(Q9X_g.arena.free_size / 1024U));
#endif

    /* Step 3: system calls and the clock tick. */
    if (Q9X_SvcInstall() != Q9_ERR_OK || Q9X_IrqTableInit() != Q9_ERR_OK ||
        Q9X_EventInit() != Q9_ERR_OK)
        Q9X_Panic("cannot allocate the service or interrupt tables", 0);
    Q9X_TrapSetHandler((uint8_t)Q9X_VEC_IRQ_BASE, tick_handler);
    Q9X_PitInit(config->ticks_per_second);
    Q9X_PicUnmask(0U);
    Q9X_OsGlobalsPut16(Q9X_OG_INIT_DONE, Q9X_OG_INIT_DONE_VALUE);

    if (Q9X_SelfTest() != 0)
        Q9X_Shutdown(1);

    /* Step 4: system modules in the order of the Q9 coldstart:
     * pre-I/O list, customization modules, I/O manager. */
    Q9X_ModuleStartList(config->preio);
    Q9X_ModuleStartList(config->extensions);
    Q9X_ModuleStartList(config->ioman);
#ifdef Q9X_PORT_AFTER_IO
    Q9X_PORT_AFTER_IO();
#endif
    report_services();

    /* Step 5: the first process with the parameter string of the init
     * module (passed with its terminating NUL). It
     * inherits three paths of the system process: the console that the
     * I/O manager opened at its start becomes stdin, stdout and stderr. */
    free_at_start = Q9X_g.arena.free_size;
    (void)free_at_start;                /* only read by the test build */
    error = Q9X_TaskFork(config->sysgo, Q9X_MT_ANY, config->system_priority,
                         (const uint8_t *)config->sysgo_params,
                         config->sysgo_params[0] != '\0'
                             ? (uint32_t)strlen(config->sysgo_params) + 1U
                             : 0U,
                         0U, FIRST_PROCESS_PATHS, 0U, &pid);
    if (error == Q9_ERR_OK) {
#if !Q9X_CFG_QUIET_BOOT
        Q9X_KPrintf("Q9X: starting '%s' as process %u\n", config->sysgo, pid);
#endif
    } else {
        Q9X_KPrintf("Q9X: cannot start '%s' (error %u)\n", config->sysgo,
                    error);
    }

    /* Step 6: idle loop of the system process. */
    for (;;) {
        Q9X_IrqDisable();
        Q9X_TaskReap();
        if (Q9X_g.forks == 0U && !announced) {
            announced = 1;
            Q9X_KPrintf("Q9X: all processes ended (%u ticks, %u switches, "
                        "%u KiB free)\n", Q9X_g.sched.ticks, Q9X_g.switches,
                        (uint32_t)(Q9X_g.arena.free_size / 1024U));
#ifdef Q9X_TEST_EXIT
            /* Test build: all process memory must have been returned. */
            if (Q9X_g.arena.free_size != free_at_start) {
                Q9X_KPrintf("Q9X: memory leak: %u bytes\n",
                            (uint32_t)(free_at_start - Q9X_g.arena.free_size));
                error = Q9_ERR_MEMFUL;
            }
            Q9X_KPrintf("Q9X: TEST %s\n", error == Q9_ERR_OK ? "PASS" : "FAIL");
            Q9X_Shutdown(error != Q9_ERR_OK);
#endif
        }
        Q9X_IrqWait();
    }
}
