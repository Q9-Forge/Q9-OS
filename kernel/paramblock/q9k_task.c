//-------------------------------------------------------------------------------------------------
// File:         q9k_task.c
//
// Description:  x86 process glue. A process switch is done by returning another process's saved
//               trap frame from the interrupt dispatcher. Supervisor-state modules run in ring 0
//               on their own stack; all other modules run in ring 3 with a separate kernel stack.
//               Also: exit/wait and signals.
// Owner:        cla / afoe
// Version:      0.13
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Named constants instead of numbers                                       | cla
// 26-11-25| 0.12| Comments: error names instead of numbers, named offsets, wording         | cla
// 26-11-27| 0.13| Signals wait while the receiver is in a service entered without INT    | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "q9k_task.h"
#include "q9k_alarm.h"
#include "q9k_console.h"
#include "q9k_debug.h"
#include "q9errno.h"
#include "q9k_event.h"
#include "q9k_lock.h"
#include "q9k_mdnode.h"
#include "q9k_osproc.h"
#include "q9k_sema.h"
#include "../core/q9k_string.h"
#include "q9k_sysglob.h"

#define EXC_FRAME_SIZE 0x14U    /* bytes an exception routine finds on its stack */

#define KSTACK_GUARD     0x51394B53U /* lowest word of a kernel stack */
#define FORK_PARAM_LIMIT 0x00100000U /* largest parameter area (1 MiB) */

//-------------------------------------------------------------------------------------------------
// Function:     frame_size
// Description:  Size of the trap frame the CPU/stubs build for this process.
// Parameter:    const Q9X_Process *process       process
// Return:       size_t                           frame size in bytes
//-------------------------------------------------------------------------------------------------
static size_t frame_size(const Q9X_Process *process)
{
    return process->user_state ? sizeof(Q9X_TrapFrame)
                               : Q9X_TRAPFRAME_KERNEL_SIZE;
}

//-------------------------------------------------------------------------------------------------
// Function:     build_frame
// Description:  Prepare the first register image of a new process. All registers start at 0 except
//               EAX, EBX, EIP, ESP, the segment registers and EFLAGS (interrupts enabled, ID flag
//               set). The image lies directly below the initial stack pointer (ring 0) or at the
//               top of the kernel stack (ring 3, with user ESP/SS).
// Parameter:    Q9X_Process *process             descriptor with memory (and kstack) already
//                                                assigned
//               uint32_t eip                     entry address
//               uint32_t eax                     initial EAX
//               uint32_t ebx                     initial EBX
//               uint32_t stack_pointer           value of ESP when the process starts
// Return:       void                             Nothing; process->saved_frame is set.
//-------------------------------------------------------------------------------------------------
static void build_frame(Q9X_Process *process, uint32_t eip, uint32_t eax,
                        uint32_t ebx, uint32_t stack_pointer)
{
    Q9X_TrapFrame *frame;
    uint16_t data_selector = process->user_state ? Q9X_SEL_UDATA
                                                 : Q9X_SEL_KDATA;

    if (process->user_state)
        frame = (Q9X_TrapFrame *)((uint8_t *)process->kstack
                                  + process->kstack_size - sizeof(*frame));
    else
        frame = (Q9X_TrapFrame *)(stack_pointer - Q9X_TRAPFRAME_KERNEL_SIZE);

    memset(frame, 0, frame_size(process));
    frame->gs = frame->fs = frame->es = frame->ds = data_selector;
    /* A system-state process can reach the system globals through FS. */
    if (!process->user_state)
        frame->fs = Q9X_SEL_SYSGLOB;
    frame->cr0 = Q9X_CR0_INITIAL;
    frame->eax = eax;
    frame->ebx = ebx;
    Q9X_PortInitializeFrame(frame, eip, stack_pointer,
                           (uint32_t)Q9X_g.os_globals,
                           process->user_state != 0U);
    frame->cs = process->user_state ? Q9X_SEL_UCODE : Q9X_SEL_KCODE;
    frame->eflags = Q9X_EFLAGS_BASE | Q9X_EFLAGS_IF | Q9X_EFLAGS_ID;
    if (process->user_state)
        frame->user_ss = Q9X_SEL_UDATA;
    process->saved_frame = frame;
    process->isr_depth = 1U;            /* resumed like an interrupted process */
}

/* ---- Q9 view of a process -------------------------------------------- */

//-------------------------------------------------------------------------------------------------
// Function:     proc_table_set
// Description:  Enter (or with NULL clear) a descriptor in the Q9 process table.
// Parameter:    uint16_t id                      process ID
//               const uint8_t *desc              process descriptor
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void proc_table_set(uint16_t id, const uint8_t *desc)
{
    if (Q9X_g.os_proc_table != NULL && id != 0U && id <= Q9X_g.procs.capacity)
        Q9X_PbPut32(Q9X_g.os_proc_table, 4U * (uint32_t)id, (uint32_t)desc);
}

//-------------------------------------------------------------------------------------------------
// Function:     os_sync
// Description:  Copy the scheduling state of a process into its Q9 descriptor (priority, age,
//               scheduling constant, state flags, queue character) and the exit status into its
//               process data.
// Parameter:    const Q9X_Process *p             process with Q9 view
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void os_sync(const Q9X_Process *p)
{
    uint32_t flags = p->user_state ? 0U : Q9X_ODS_SYSTEM;
    uint32_t queue;

    if (p->os_desc == NULL)
        return;
    switch (p->state) {
    case Q9X_PROC_RUNNING:  queue = Q9X_ODQ_RUNNING; break;
    case Q9X_PROC_ACTIVE:   queue = Q9X_ODQ_ACTIVE; break;
    case Q9X_PROC_SLEEPING: queue = Q9X_ODQ_SLEEP; break;
    case Q9X_PROC_WAITING:  queue = Q9X_ODQ_WAIT; break;
    case Q9X_PROC_SUSPENDED: queue = Q9X_ODQ_SUSPEND; break;
    case Q9X_PROC_DEBUG:    queue = Q9X_ODQ_DEBUG; break;
    default:                queue = Q9X_ODQ_DEAD; flags |= Q9X_ODS_DEAD; break;
    }
    Q9X_PbPut16(p->os_desc, Q9X_OD_PRIORITY, p->priority);
    Q9X_PbPut16(p->os_desc, Q9X_OD_AGE, p->age);
    Q9X_PbPut32(p->os_desc, Q9X_OD_SCHED, (uint32_t)p->priority + p->age);
    Q9X_PbPut32(p->os_desc, Q9X_OD_STATE, flags);
    Q9X_PbPut32(p->os_desc, Q9X_OD_QUEUE, queue);
    /* Threads share the process data; its status is the process's. */
    if (p->os_data != NULL && p->thread_of == 0U)
        Q9X_PbPut32(p->os_data, Q9X_PDA_EXIT_STATUS, p->exit_status);
}

//-------------------------------------------------------------------------------------------------
// Function:     os_view_create
// Description:  Allocate the descriptor and the process data in the Q9 layout, fill in the
//               identity fields and enter the process in the Q9 process table.
// Parameter:    Q9X_Process *p                   freshly allocated process (id, parent, priority,
//                                                state set)
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_MEMFUL.
//-------------------------------------------------------------------------------------------------
static uint32_t os_view_create(Q9X_Process *p)
{
    p->os_desc = Q9X_KAlloc(Q9X_OD_SIZE);
    p->os_data = Q9X_KAlloc(Q9X_PDA_SIZE);
    if (p->os_desc == NULL || p->os_data == NULL) {
        if (p->os_desc != NULL)
            (void)Q9X_ArenaFree(&Q9X_g.arena, p->os_desc, Q9X_OD_SIZE);
        if (p->os_data != NULL)
            (void)Q9X_ArenaFree(&Q9X_g.arena, p->os_data, Q9X_PDA_SIZE);
        p->os_desc = p->os_data = NULL;
        return Q9_ERR_MEMFUL;
    }
    Q9X_PbPut32(p->os_desc, Q9X_OD_ID, p->id);
    Q9X_PbPut32(p->os_desc, Q9X_OD_PARENT, p->parent_id);
    Q9X_PbPut32(p->os_desc, Q9X_OD_DATA, (uint32_t)p->os_data);
    Q9X_PbPut32(p->os_desc, Q9X_OD_START,
                Q9X_g.os_globals != NULL
                    ? Q9X_PbGet32(Q9X_g.os_globals, Q9X_OG_SECONDS) : 0U);
    Q9X_PbPut32(p->os_desc, Q9X_OD_START_TICKS, Q9X_g.sched.ticks);
    Q9X_PbPut32(p->os_data, Q9X_PDA_MAIN_ID, p->id);
    /* Inherit group.user and module directories. Kernel-created processes
     * start as superuser in the root module directory. */
    {
        const Q9X_Process *parent = Q9X_ProcLookup(&Q9X_g.procs, p->parent_id);
        uint8_t *exec_dir = Q9X_MdNodeRoot();
        uint8_t *data_dir = Q9X_MdNodeRoot();

        uint32_t owner = 0U;
        if (parent != NULL && parent != p && parent->os_data != NULL) {
            owner = Q9X_PbGet32(parent->os_data, Q9X_PDA_USER);
            exec_dir = (uint8_t *)Q9X_PbGet32(parent->os_data, Q9X_PDA_EXEC_DIR);
            data_dir = (uint8_t *)Q9X_PbGet32(parent->os_data, Q9X_PDA_DATA_DIR);
        }
        Q9X_PbPut32(p->os_data, Q9X_PDA_USER, owner);
        Q9X_PbPut32(p->os_data, Q9X_PDA_EXEC_DIR, (uint32_t)exec_dir);
        Q9X_PbPut32(p->os_data, Q9X_PDA_DATA_DIR, (uint32_t)data_dir);
        Q9X_MdNodeUseDir(exec_dir, 1);
        Q9X_MdNodeUseDir(data_dir, 1);
    }
    /* Table of owned memory: one entry for the process memory block. */
    Q9X_PbPut32(p->os_data, Q9X_PDA_MEM_TABLE, Q9X_PDA_MEM_TABLE_SIZE);
    Q9X_PbPut32(p->os_data, Q9X_PDA_MEM_TABLE + 8U, (uint32_t)p->memory);
    Q9X_PbPut32(p->os_data, Q9X_PDA_MEM_TABLE + 12U,
                p->memory != NULL ? (uint32_t)p->memory_size : 0U);
    os_sync(p);
    proc_table_set(p->id, p->os_desc);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     free_descriptor
// Description:  Release the descriptor of a process for good: Q9 view, process table entry and the
//               slot in our own table.
// Parameter:    Q9X_Process *p                   process that is off all queues
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void free_descriptor(Q9X_Process *p)
{
    proc_table_set(p->id, NULL);
    if (p->os_desc != NULL) {
        Q9X_LockDequeue(p->os_desc);    /* never leave it in a lock ring */
        (void)Q9X_ArenaFree(&Q9X_g.arena, p->os_desc, Q9X_OD_SIZE);
    }
    if (p->os_data != NULL) {
        /* Its two module directories are used once less. */
        Q9X_MdNodeUseDir((uint8_t *)Q9X_PbGet32(p->os_data, Q9X_PDA_EXEC_DIR),
                         -1);
        Q9X_MdNodeUseDir((uint8_t *)Q9X_PbGet32(p->os_data, Q9X_PDA_DATA_DIR),
                         -1);
        if (p->thread_of == 0U)         /* threads share the main's data */
            (void)Q9X_ArenaFree(&Q9X_g.arena, p->os_data, Q9X_PDA_SIZE);
    }
    p->os_desc = p->os_data = NULL;
    (void)Q9X_ProcFree(&Q9X_g.procs, p);
}

/* Thread helpers (defined at the end of this file). */
static void drop_thread(Q9X_Process *thread);
static void kill_process(Q9X_Process *target, uint32_t status);

/* ---- calls into the I/O manager -------------------------------------------- */

//-------------------------------------------------------------------------------------------------
// Function:     io_fork
// Description:  Tell the I/O manager about a new process (Q$Iofork, called from system state).
//               Without an I/O manager the result is QErr$UnkSvc.
// Parameter:    uint16_t parent_id               parent process
//               uint16_t child_id                new child process
//               uint16_t paths                   number of paths the child inherits
// Return:       uint32_t                         Error code of the I/O manager.
//-------------------------------------------------------------------------------------------------
static uint32_t io_fork(uint16_t parent_id, uint16_t child_id, uint16_t paths)
{
    uint8_t block[Q9X_IOFORK_SIZE];

    memset(block, 0, sizeof(block));
    Q9X_PbPut16(block, Q9X_PB_CODE, Q9_IO_IOFORK);
    Q9X_PbPut16(block, Q9X_PB_EDITION, Q9X_SVC_EDITION);
    Q9X_PbPut32(block, Q9X_PB_PARAMSIZE, sizeof(block));
    Q9X_PbPut32(block, Q9X_IOFORK_PARENT, parent_id);
    Q9X_PbPut32(block, Q9X_IOFORK_CHILD, child_id);
    Q9X_PbPut32(block, Q9X_IOFORK_PATHS, paths);
    return Q9X_SvcCallSystem(block);
}

//-------------------------------------------------------------------------------------------------
// Function:     io_exit
// Description:  Tell the I/O manager that a process ends (Q$Ioexit).
// Parameter:    uint16_t process_id              process ID
// Return:       uint32_t                         error code of the I/O manager
//-------------------------------------------------------------------------------------------------
static uint32_t io_exit(uint16_t process_id)
{
    uint8_t block[Q9X_IOEXIT_SIZE];

    memset(block, 0, sizeof(block));
    Q9X_PbPut16(block, Q9X_PB_CODE, Q9_IO_IOEXIT);
    Q9X_PbPut16(block, Q9X_PB_EDITION, Q9X_SVC_EDITION);
    Q9X_PbPut32(block, Q9X_PB_PARAMSIZE, sizeof(block));
    Q9X_PbPut32(block, Q9X_IOEXIT_PROCID, process_id);
    Q9X_PbPut32(block, Q9X_IOEXIT_PATHS, 0U);      /* close every path */
    return Q9X_SvcCallSystem(block);
}

//-------------------------------------------------------------------------------------------------
// Function:     create_process
// Description:  Common part of process creation: allocate data+stack memory, the kernel stack
//               (user state only) and a descriptor.
// Parameter:    size_t memory_size               bytes for static data plus stack
//               int user_state                   non-zero: ring 3 process
//               uint16_t priority                process priority
//               uint16_t parent_id               creating process, 0 = kernel
//               const char *name                 diagnostic name
//               Q9X_Process **process            receives the descriptor
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_MEMFUL or Q9_ERR_PRCFUL.
//-------------------------------------------------------------------------------------------------
static uint32_t create_process(size_t memory_size, int user_state,
                               uint16_t priority, uint16_t parent_id,
                               const char *name, Q9X_Process **process)
{
    Q9X_Process *p = NULL;
    void *memory = NULL;
    void *kstack = NULL;
    size_t kstack_size = Q9X_CFG_KSTACK_SIZE;
    uint32_t error;

    Q9X_TaskReap();                     /* recycle a dead process first */
    error = Q9X_ArenaAlloc(&Q9X_g.arena, &memory_size, &memory);
    if (error == Q9_ERR_OK && user_state)
        error = Q9X_ArenaAlloc(&Q9X_g.arena, &kstack_size, &kstack);
    if (error == Q9_ERR_OK)
        error = Q9X_ProcAlloc(&Q9X_g.procs, &p);
    if (error != Q9_ERR_OK) {
        if (kstack != NULL)
            (void)Q9X_ArenaFree(&Q9X_g.arena, kstack, kstack_size);
        if (memory != NULL)
            (void)Q9X_ArenaFree(&Q9X_g.arena, memory, memory_size);
        return error;
    }
    p->priority = priority;
    p->parent_id = parent_id;
    p->user_state = user_state ? 1U : 0U;
    p->memory = memory;
    p->memory_size = memory_size;
    p->kstack = kstack;
    p->kstack_size = kstack != NULL ? kstack_size : 0U;
    if (kstack != NULL)
        *(uint32_t *)kstack = KSTACK_GUARD;
    p->name = name;
    if (os_view_create(p) != Q9_ERR_OK) {
        free_descriptor(p);
        if (kstack != NULL)
            (void)Q9X_ArenaFree(&Q9X_g.arena, kstack, kstack_size);
        (void)Q9X_ArenaFree(&Q9X_g.arena, memory, memory_size);
        return Q9_ERR_MEMFUL;
    }
    ++Q9X_g.forks;
    *process = p;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskInit
// Description:  Turn the boot context into the system process (ID 1): it owns the boot stack, is
//               never queued and runs whenever nothing else is active.
// Parameter:    void                             no parameter
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_PRCFUL or Q9_ERR_MEMFUL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskInit(void)
{
    Q9X_Process *system = NULL;
    uint32_t error = Q9X_ProcAlloc(&Q9X_g.procs, &system);

    if (error != Q9_ERR_OK)
        return error;
    system->name = "system";
    Q9X_SchedInit(&Q9X_g.sched, system, (uint16_t)Q9X_CFG_SLICE_TICKS);
    return os_view_create(system);
}

/* ---- process image (fork and chain) ---------------------------------------- */

//-------------------------------------------------------------------------------------------------
// Function:     check_program
// Description:  Parameter checks shared by fork and chain: only program modules in object code
//               run.
// Parameter:    const Q9X_ModDirEntry *entry     module directory entry
//               const uint8_t *params            parameter area
//               uint32_t param_size              its size
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t check_program(const Q9X_ModDirEntry *entry,
                              const uint8_t *params, uint32_t param_size)
{
    if (param_size > FORK_PARAM_LIMIT || (param_size != 0U && params == NULL))
        return Q9_ERR_PARAM;
    if (entry->info.type != Q9X_MT_PROGRAM || entry->info.language != 1U)
        return Q9_ERR_NEMOD;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     image_size
// Description:  Size of a process memory block: static data, stack (module stack + extra memory),
//               parameter copy and fork record.
// Parameter:    const Q9X_ModDirEntry *entry     program module
//               uint32_t param_area              parameter size rounded to 4
//               uint32_t extra_memory            extra stack requested by the creator
//               uint32_t *total                  receives the size
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_MEMFUL (overflow).
//-------------------------------------------------------------------------------------------------
static uint32_t image_size(const Q9X_ModDirEntry *entry, uint32_t param_area,
                           uint32_t extra_memory, uint32_t *total)
{
    uint32_t stack_size = entry->info.stack_size < Q9X_CFG_MIN_STACK
        ? Q9X_CFG_MIN_STACK : entry->info.stack_size;

    uint32_t error = q9_process_image_size(entry->info.data_size, stack_size, extra_memory,
                                           param_area, Q9X_FP_SIZE, total);
    return error || *total > UINT32_MAX - Q9X_ARENA_GRANULE ? Q9_ERR_MEMFUL : Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     prepare_statics
// Description:  Build the static data area of a module at the bottom of a block.
// Parameter:    const Q9X_ModDirEntry *entry     module directory entry
//               void *memory                     memory block
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_BMID
//-------------------------------------------------------------------------------------------------
static uint32_t prepare_statics(const Q9X_ModDirEntry *entry, void *memory)
{
    memset(memory, 0, entry->info.data_size);
    if (Q9X_ApplyRelocations(entry->module, entry->info.size,
                             (uint8_t *)memory, entry->info.data_size,
                             (uint32_t)entry->module,
                             (uint32_t)memory) != Q9X_MODULE_OK)
        return Q9_ERR_BMID;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     param_top
// Description:  Where the parameter copy lies: below the fork record at the top.
// Parameter:    const Q9X_Process *process       process
//               uint32_t param_area              size of the parameter area
// Return:       uint8_t *                        start of the parameter copy
//-------------------------------------------------------------------------------------------------
static uint8_t *param_top(const Q9X_Process *process, uint32_t param_area)
{
    return (uint8_t *)process->memory + process->memory_size
        - Q9X_FP_SIZE - param_area;
}

//-------------------------------------------------------------------------------------------------
// Function:     start_image
// Description:  Memory image and entry state as in the Q9 interface:
//                 memory block = static data | stack | copy of the parameters |
//                                fork parameter record (Q9X_FP_*, 32 bytes)
//                 EAX = address of the fork parameter record
//                 EBX = static data base + data bias of the module header
//                 ESP = address of the parameter copy (the stack grows down from there)
//               The parameters must already be copied (param_top).
// Parameter:    Q9X_Process *process             process with its memory block
//               const Q9X_ModDirEntry *entry     program module
//               uint16_t priority                priority recorded for the program
//               uint32_t param_area              parameter size rounded to 4
//               uint32_t param_size              parameter size
//               uint16_t path_count              number of inherited paths
// Return:       uint8_t *                        The fork parameter record.
//-------------------------------------------------------------------------------------------------
static uint8_t *start_image(Q9X_Process *process, const Q9X_ModDirEntry *entry,
                            uint16_t priority, uint32_t param_area,
                            uint32_t param_size, uint16_t path_count)
{
    uint8_t *top = (uint8_t *)process->memory + process->memory_size;
    uint8_t *record = top - Q9X_FP_SIZE;
    uint8_t *param_copy = param_top(process, param_area);

    Q9X_PbPut32(record, Q9X_FP_PROCID, process->id);
    Q9X_PbPut32(record, Q9X_FP_OWNER, Q9X_PbGet32(process->os_data, Q9X_PDA_USER));
    Q9X_PbPut16(record, Q9X_FP_PRIORITY, priority);
    Q9X_PbPut16(record, Q9X_FP_PATHS, path_count);
    Q9X_PbPut32(record, Q9X_FP_PARSIZE, param_size);
    Q9X_PbPut32(record, Q9X_FP_MEMSIZE, (uint32_t)process->memory_size);
    Q9X_PbPut32(record, Q9X_FP_PARAMS, (uint32_t)param_copy);
    Q9X_PbPut32(record, Q9X_FP_MEMEND, (uint32_t)top);
    Q9X_PbPut32(record, Q9X_FP_MODHEAD, (uint32_t)entry->module);
    Q9X_PbPut32(process->os_data, Q9X_PDA_MODULE, (uint32_t)entry->module);
    Q9X_PbPut32(process->os_data, Q9X_PDA_STATICS, (uint32_t)process->memory);
    Q9X_PbPut32(process->os_data, Q9X_PDA_MEM_TABLE + 8U,
                (uint32_t)process->memory);
    Q9X_PbPut32(process->os_data, Q9X_PDA_MEM_TABLE + 12U,
                (uint32_t)process->memory_size);

    build_frame(process, (uint32_t)entry->module + entry->info.exec_offset,
                (uint32_t)record,
                (uint32_t)process->memory + entry->info.data_bias,
                (uint32_t)param_copy);
    return record;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskFork
// Description:  Create a process from a module: link it, allocate data + stack, build the static
//               data area (initialized data, relocation) and activate it. Modules with the
//               supervisor-state attribute run in ring 0, all others in ring 3. Memory image and
//               entry state follow the Q9 interface:
//                 memory block = static data | stack | copy of the parameters |
//                                fork parameter record (Q9X_FP_*, 32 bytes)
//                 EAX = address of the fork parameter record
//                 EBX = static data base + data bias of the module header
//                 ESP = address of the parameter copy (the stack grows down from there)
//                 no return address: the process ends itself with Q$Exit
// Parameter:    const char *name                 module name
//               uint16_t type                    required module type, Q9X_MT_ANY = any
//               uint16_t priority                process priority
//               const uint8_t *params            parameter area to copy, may be NULL when size is
//                                                0
//               uint32_t param_size              size of the parameter area in bytes
//               uint32_t extra_memory            bytes added to the stack area of the module
//               uint16_t path_count              number of inherited I/O paths (recorded only)
//               uint16_t parent_id               creating process, 0 = kernel or orphan
//               uint16_t *process_id             optional: receives the new process ID
// Return:       uint32_t                         Q9_ERR_OK or the error of the failing step.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskFork(const char *name, uint16_t type, uint16_t priority,
                      const uint8_t *params, uint32_t param_size,
                      uint32_t extra_memory, uint16_t path_count,
                      uint16_t parent_id, uint16_t *process_id)
{
    Q9X_ModDirEntry *entry = NULL;
    uint32_t error;

    if (param_size > FORK_PARAM_LIMIT || (param_size != 0U && params == NULL))
        return Q9_ERR_PARAM;
    error = Q9X_ModDirLink(&Q9X_g.moddir, name, type, &entry);
    if (error != Q9_ERR_OK)
        return error;
    return Q9X_TaskForkModule(entry, priority, params, param_size,
                              extra_memory, path_count, parent_id, process_id);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskForkModule
// Description:  Create a process from a module the caller has already linked (Q$Forkm and the
//               second half of Q$Fork). The link belongs to the new process; on failure it is
//               dropped.
// Parameter:    Q9X_ModDirEntry *entry           linked directory entry others as Q9X_TaskFork
//               uint16_t priority                priority
//               const uint8_t *params            parameter area
//               uint32_t param_size              its size
//               uint32_t extra_memory            additional memory
//               uint16_t path_count              paths to inherit
//               uint16_t parent_id               parent, 0 = none
//               uint16_t *process_id             process ID
// Return:       uint32_t                         Q9_ERR_OK or the error of the failing step.
//-------------------------------------------------------------------------------------------------
struct fork_start {
    Q9X_ModDirEntry *entry;
    Q9X_Process *process;
    uint8_t *record;
    const uint8_t *params;
    uint32_t param_size, param_area, extra_memory;
    uint16_t priority, path_count, parent_id, *process_id;
};

static int fork_reserve(void *context)
{
    struct fork_start *start = context;
    Q9X_ModDirEntry *entry = start->entry;
    uint32_t total;
    uint32_t error = check_program(entry, start->params, start->param_size);
    if (!error)
        error = image_size(entry, start->param_area, start->extra_memory, &total);
    if (!error)
        error = create_process(total, (entry->info.attributes & Q9X_MA_SUPSTAT) == 0U,
                               start->priority, start->parent_id, Q9X_ModDirName(entry),
                               &start->process);
    if (!error) start->process->module_entry = entry;
    return error;
}

static int fork_prepare(void *context)
{
    struct fork_start *start = context;
    Q9X_Process *process = start->process;
    uint32_t error = prepare_statics(start->entry, process->memory);
    if (error) return error;
    if (start->param_size)
        memcpy(param_top(process, start->param_area), start->params, start->param_size);
    start->record = start_image(process, start->entry, start->priority, start->param_area,
                                start->param_size, start->path_count);
    return Q9_ERR_OK;
}

static int fork_inherit(void *context)
{
    struct fork_start *start = context;
    uint32_t error = io_fork(Q9X_g.sched.current->id, start->process->id, start->path_count);
    if (error != Q9_ERR_UNKSVC) return error;
    Q9X_PbPut16(start->record, Q9X_FP_PATHS, 0U);
    return Q9_ERR_OK;
}

static int fork_publish(void *context)
{
    struct fork_start *start = context;
    Q9X_Process *process = start->process;
    if (start->process_id) *start->process_id = process->id;
    if (!Q9X_DebugForkHook(process))
        Q9X_SchedActivate(&Q9X_g.sched, process);
    os_sync(process);
    return Q9_ERR_OK;
}

static void fork_discard(void *context)
{
    struct fork_start *start = context;
    Q9X_Process *process = start->process;
    if (!process) {
        (void)Q9X_ModDirUnlink(&Q9X_g.moddir, start->entry);
        return;
    }
    /* The image never ran, so no parent can wait on it. */
    process->parent_id = 0U;
    process->state = Q9X_PROC_DEAD;
    Q9X_g.reap_pending = process;
    Q9X_TaskReap();
}

uint32_t Q9X_TaskForkModule(Q9X_ModDirEntry *entry, uint16_t priority,
                            const uint8_t *params, uint32_t param_size,
                            uint32_t extra_memory, uint16_t path_count,
                            uint16_t parent_id, uint16_t *process_id)
{
    static const Q9_ProcessStart ops = {
        fork_reserve, fork_prepare, fork_inherit, fork_publish, fork_discard
    };
    struct fork_start start = {
        .entry = entry, .params = params, .param_size = param_size,
        .param_area = (param_size + 3U) & ~3U, .extra_memory = extra_memory,
        .priority = priority, .path_count = path_count, .parent_id = parent_id,
        .process_id = process_id,
    };
    return q9_process_start(&ops, &start);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskChain
// Description:  Q$Chain: the running process continues with another program: same process ID,
//               parent, children and I/O paths, a new memory block with the new module's static
//               data, stack and parameters. The new image is built first, so a failure leaves the
//               caller running; then the old memory, module, libraries and alarms are released and
//               the caller's register frame is replaced. Only a user-state process calling from
//               its own code can chain, and only to a user-state program.
// Parameter:    Q9X_ModDirEntry *entry           linked program module (the link passes to the
//                                                process)
//               uint16_t priority                new priority, 0 = keep
//               const uint8_t *params            parameter area to copy (as for Q$Fork)
//               uint32_t param_size              size of the parameter area in bytes
//               uint32_t extra_memory            bytes added to the stack area
//               uint16_t path_count              number of inherited I/O paths
//               Q9X_TrapFrame *frame             register frame of the caller's service call
// Return:       uint32_t                         Q9_ERR_OK (the frame now starts the new program)
//                                                or an error; on an error the link of entry is
//                                                dropped.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskChain(Q9X_ModDirEntry *entry, uint16_t priority,
                       const uint8_t *params, uint32_t param_size,
                       uint32_t extra_memory, uint16_t path_count,
                       Q9X_TrapFrame *frame)
{
    Q9X_Process *p = Q9X_g.sched.current;
    uint32_t param_area = (param_size + 3U) & ~3U;
    void *memory = NULL;
    size_t size;
    uint32_t total = 0U;
    uint32_t error;
    uint16_t i;

    error = check_program(entry, params, param_size);
    /* [PROVISIONAL] With other threads alive the chain fails with
     * Q9_ERR_TSTATE. */
    if (error == Q9_ERR_OK && Q9X_TaskOwner(p)->threads > 1U)
        error = Q9_ERR_TSTATE;
    if (error == Q9_ERR_OK &&
        (!p->user_state || (entry->info.attributes & Q9X_MA_SUPSTAT) != 0U ||
         p->kstack == NULL ||
         (uint8_t *)frame != (uint8_t *)p->kstack + p->kstack_size
                                 - sizeof(Q9X_TrapFrame)))
        error = Q9_ERR_PARAM;
    if (error == Q9_ERR_OK)
        error = image_size(entry, param_area, extra_memory, &total);
    size = total;
    if (error == Q9_ERR_OK)
        error = Q9X_ArenaAlloc(&Q9X_g.arena, &size, &memory);
    if (error == Q9_ERR_OK && prepare_statics(entry, memory) != Q9_ERR_OK) {
        (void)Q9X_ArenaFree(&Q9X_g.arena, memory, size);
        error = Q9_ERR_BMID;
    }
    if (error != Q9_ERR_OK) {
        (void)Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
        return error;
    }
    /* The parameters still lie in the old image: copy them first. */
    if (param_size != 0U)
        memcpy((uint8_t *)memory + size - Q9X_FP_SIZE - param_area,
               params, param_size);

    /* Release the old program. */
    Q9X_AlarmForget(p->id);
    for (i = 0U; i < Q9X_PROC_TRAPS; ++i)
        Q9X_SvcTrapRelease(p, i, 0);
    (void)Q9X_ArenaFree(&Q9X_g.arena, p->memory, p->memory_size);
    q9_release_memory((Q9_Memory){&Q9X_g.arena,p->blocks,Q9X_PROC_MEMBLOCKS,NULL});
    if (p->module_entry != NULL)
        (void)Q9X_ModDirUnlink(&Q9X_g.moddir,
                               (Q9X_ModDirEntry *)p->module_entry);
    for (i = 0U; i < Q9X_PROC_LIBS; ++i) {
        if (p->libs[i] != NULL)
            (void)Q9X_ModDirUnlink(&Q9X_g.moddir,
                                   (Q9X_ModDirEntry *)p->libs[i]);
        p->libs[i] = NULL;
        p->lib_mem[i] = NULL;           /* freed with the blocks above */
        p->lib_mem_size[i] = 0U;
        if (p->os_data != NULL) {
            Q9X_PbPut32(p->os_data, Q9X_PDA_LIB_MODULES + 4U * i, 0U);
            Q9X_PbPut32(p->os_data, Q9X_PDA_LIB_STATICS + 4U * i, 0U);
        }
    }
    p->icpt_handler = 0U;               /* signals end the new program */
    p->icpt_active = 0U;
    p->signal_queue = (Q9_SignalQueue){0};
    p->sig_mask = 0U;

    /* Start the new one in place of the old frame. */
    p->memory = memory;
    p->memory_size = size;
    p->module_entry = entry;
    p->name = Q9X_ModDirName(entry);
    if (priority != 0U)
        p->priority = priority;
    (void)start_image(p, entry, p->priority, param_area, param_size,
                      path_count);
    os_sync(p);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskCreateKernel
// Description:  Create a system-state process running a kernel function (cdecl call layout:
//               argument and the exit stub as return address on the stack); the function's return
//               value becomes the exit status.
// Parameter:    Q9X_TaskEntry entry              function to run
//               void *argument                   its argument
//               uint16_t priority                process priority
//               uint32_t stack_size              stack size in bytes
//               const char *name                 diagnostic name
//               uint16_t *process_id             optional: receives the new process ID
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_MEMFUL or Q9_ERR_PRCFUL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskCreateKernel(Q9X_TaskEntry entry, void *argument,
                              uint16_t priority, uint32_t stack_size,
                              const char *name, uint16_t *process_id)
{
    Q9X_Process *process = NULL;
    uint32_t stack_pointer;
    uint32_t initial_eax = 0U;
    uint32_t error;

    if (stack_size < Q9X_CFG_MIN_STACK)
        stack_size = Q9X_CFG_MIN_STACK;
    error = create_process(stack_size, 0, priority, 0U, name, &process);
    if (error != Q9_ERR_OK)
        return error;
    stack_pointer = Q9X_PortPrepareKernelStack(
        (uint32_t)((uint8_t *)process->memory + process->memory_size),
        (uint32_t)argument, (uint32_t)Q9X_TaskExitStub, &initial_eax);
    build_frame(process, (uint32_t)entry, initial_eax, 0U, stack_pointer);
    Q9X_PortSetKernelReturn((Q9X_TrapFrame *)process->saved_frame,
                            (uint32_t)Q9X_TaskExitStub);
    if (process_id != NULL)
        *process_id = process->id;
    Q9X_SchedActivate(&Q9X_g.sched, process);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     finish_sleep
// Description:  A process that slept with Q$Sleep runs again: write the ticks that were left (0
//               when the time was up or there was no limit) and the signal that ended the sleep (0
//               for the wake-up signal and Q$Aproc) into its block.
// Parameter:    Q9X_Process *p                   process about to resume
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void finish_sleep(Q9X_Process *p)
{
    uint32_t left = 0U;

    if (p->sleep_until != 0U &&
        (int32_t)(p->sleep_until - Q9X_g.sched.ticks) > 0)
        left = p->sleep_until - Q9X_g.sched.ticks;
    Q9X_PbPut32(p->sleep_block, Q9X_SLEEP_TICKS, left);
    Q9X_PbPut32(p->sleep_block, Q9X_SLEEP_SIGNAL, p->sleep_signal);
    p->sleep_block = NULL;
    p->sleep_until = 0U;
    p->sleep_signal = 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskSwitch
// Description:  Store the interrupted context in the current process and resume the process the
//               scheduler selects. A process that just died is queued for cleanup; it is reaped
//               later, once the CPU has left its stack. The interrupt nesting depth travels with
//               the process: a process that blocked in system state resumes inside its nested
//               dispatch.
// Parameter:    Q9X_TrapFrame *frame             trap frame of the current process
// Return:       Q9X_TrapFrame *                  Trap frame of the process to run next.
//-------------------------------------------------------------------------------------------------
Q9X_TrapFrame *Q9X_TaskSwitch(Q9X_TrapFrame *frame)
{
    Q9X_Process *previous = Q9X_g.sched.current;
    Q9X_Process *next;

    Q9X_TaskReap();
    previous->saved_frame = frame;
    previous->isr_depth = Q9X_g.isr_depth;
    /* A kernel stack that ran over its end has destroyed the memory
     * below it; say so once, the system is no longer reliable. */
    if (previous->kstack != NULL &&
        *(uint32_t *)previous->kstack != KSTACK_GUARD) {
        Q9X_KPrintf("Q9X: kernel stack of process %u (%s) overflowed\n",
                    previous->id, previous->name != NULL ? previous->name : "?");
        *(uint32_t *)previous->kstack = KSTACK_GUARD;
    }
    next = Q9X_SchedSwitch(&Q9X_g.sched);
    Q9X_g.isr_depth = next->isr_depth;
    if (next->sleep_block != NULL)
        finish_sleep(next);
    Q9X_DebugSwitch(previous, next);    /* breakpoints, interrupted debugger */
    if (previous->state == Q9X_PROC_DEAD)
        Q9X_g.reap_pending = previous;
    if (next != previous) {
        ++Q9X_g.switches;
        /* Threads: each has its own value of the word it named (service
         * 42); keep the leaving thread's value, install the next one's. */
        if (previous->tls_ptr != 0U && previous->state != Q9X_PROC_DEAD &&
            previous->state != Q9X_PROC_FREE)
            previous->tls_value = *(const uint32_t *)previous->tls_ptr;
        if (next->tls_ptr != 0U)
            *(uint32_t *)next->tls_ptr = next->tls_value;
    }
    /* Interrupts from ring 3 must land on the new process's kernel stack. */
    if (next->user_state)
        Q9X_TssSetKernelStack((uint32_t)next->kstack + next->kstack_size);
    os_sync(previous);
    os_sync(next);
    Q9X_MdNodeSelect(next->os_data);    /* its module directories */
    Q9X_OsGlobalsPut32(Q9X_OG_CUR_PROC, (uint32_t)next->os_desc);
    return (Q9X_TrapFrame *)next->saved_frame;
}

static int end_group(Q9X_Process *main, uint32_t status);

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskExitCurrent
// Description:  Terminate the running process (Q$Exit): the I/O manager closes its paths while
//               the process is still current, then the switch happens on return from the
//               current interrupt.
// Parameter:    uint32_t status                  exit status
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_TaskExitCurrent(uint32_t status)
{
    Q9X_Process *current = Q9X_g.sched.current;

    if (current == Q9X_g.sched.idle)
        Q9X_Panic("system process tried to exit", 0);
    /* Q$Exit of any thread ends the whole process with all its threads. */
    if (Q9X_TaskOwner(current)->threads != 0U &&
        end_group(Q9X_TaskOwner(current), status))
        return;
    current->exit_status = status;
    Q9X_DebugProcessEnd(current);       /* its debugged processes */
    (void)io_exit(current->id);
    current->exit_status = status;
    current->state = Q9X_PROC_DEAD;
    os_sync(current);
    Q9X_g.sched.resched = 1U;
}

//-------------------------------------------------------------------------------------------------
// Function:     raise_exception
// Description:  Hand an exception of a user-state process to the routine it set with Q$Strap:
//               below the exception stack (or the current stack when none was given) go the old
//               EAX, the old ESP, the error code and the old EIP; the routine then starts with EAX
//               = the exception number and ESP pointing one word below that record.
// Parameter:    Q9X_Process *current             faulting process (user state)
//               Q9X_TrapFrame *frame             its register frame
// Return:       int                              Non-zero when the routine takes the exception.
//-------------------------------------------------------------------------------------------------
static int raise_exception(Q9X_Process *current, Q9X_TrapFrame *frame)
{
    uint32_t vector = frame->vector;
    uint32_t routine;
    uint32_t stack;
    uint8_t *top;

    if (current->os_data == NULL || vector >= Q9X_PDA_EXC_COUNT)
        return 0;
    routine = Q9X_PbGet32(current->os_data, Q9X_PDA_EXC_ROUTINES + 4U * vector);
    if (routine == 0U)
        return 0;
    stack = Q9X_PbGet32(current->os_data, Q9X_PDA_EXC_STACKS + 4U * vector);
    if (stack == 0U)
        stack = frame->user_esp;
    if (stack < EXC_FRAME_SIZE)
        return 0;
    top = (uint8_t *)stack;
    Q9X_PbPut32(top - 4, 0U, frame->eax);
    Q9X_PbPut32(top - 8, 0U, frame->user_esp);
    Q9X_PbPut32(top - 12, 0U, Q9X_TrapErrorCode);
    Q9X_PbPut32(top - 16, 0U, frame->eip);
    frame->eax = vector;
    frame->user_esp = stack - EXC_FRAME_SIZE;
    frame->eip = routine;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskFault
// Description:  Default treatment of an exception or unexpected software interrupt: a user-state
//               process with an exception routine (Q$Strap) continues there, any other faulting
//               process is terminated; a fault of the kernel itself (system process, before the
//               scheduler runs, or ring 0 code of a user-state process) is fatal.
// Parameter:    Q9X_TrapFrame *frame             trap frame of the faulting context
// Return:       void                             Nothing (does not return on a kernel fault).
//-------------------------------------------------------------------------------------------------
void Q9X_TaskFault(Q9X_TrapFrame *frame)
{
    Q9X_Process *current = Q9X_g.sched.current;

    if (current == NULL || current == Q9X_g.sched.idle ||
        (current->user_state && (frame->cs & 3U) == 0U))
        Q9X_Panic("unhandled trap in kernel context", frame);
    if (current->user_state && raise_exception(current, frame))
        return;
    if (Q9X_DebugFault(current, frame, Q9X_EXIT_TRAP_BASE + frame->vector))
        return;                         /* a debugged child stops instead */
    Q9X_KPrintf("Q9X: process %u (%s) killed by trap %u at %08x\n",
                current->id, current->name, frame->vector, frame->eip);
    Q9X_TaskExitCurrent(Q9X_EXIT_TRAP_BASE + frame->vector);
}

/* ---- exit status and Q$Wait ----------------------------------------------- */

//-------------------------------------------------------------------------------------------------
// Function:     finish_wait
// Description:  Hand a terminated child to its waiting parent and free the descriptor.
// Parameter:    uint8_t *block                   parameter block of the call
//               Q9X_Process *child               child process
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void finish_wait(uint8_t *block, Q9X_Process *child)
{
    Q9X_PbPut32(block, Q9X_WAIT_CHILD, child->id);
    Q9X_PbPut32(block, Q9X_WAIT_STATUS, child->exit_status);
    free_descriptor(child);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskReap
// Description:  Free memory, kernel stack and module link of the pending dead process (must not
//               run on that process's own stack). Its children become orphans. The descriptor is
//               kept as a zombie while a parent may still ask for the exit status; a parent
//               already in Q$Wait is woken.
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void *reap_child_at(void *context, unsigned slot, Q9_Child *out)
{
    Q9X_ProcTable *table = context;
    Q9X_Process *child = &table->slots[slot];
    if (child->state == Q9X_PROC_FREE) return NULL;
    *out = (Q9_Child){child->id, child->parent_id, child->state == Q9X_PROC_ZOMBIE};
    return child;
}

static void reap_orphan(void *context, void *record)
{
    (void)context;
    Q9X_Process *child = record;
    child->parent_id = 0U;
    if (child->os_desc != NULL)
        Q9X_PbPut32(child->os_desc, Q9X_OD_PARENT, 0U);
}

static void reap_orphan_zombie(void *context, void *record)
{
    reap_orphan(context, record);
    free_descriptor(record);
}

void Q9X_TaskReap(void)
{
    Q9X_Process *dead = Q9X_g.reap_pending;
    Q9X_Process *parent;
    uint16_t notify_id;
    uint32_t notify_signal;
    uint16_t i;

    if (dead == NULL || dead == Q9X_g.sched.current)
        return;
    Q9X_g.reap_pending = NULL;
    if (dead->thread_of != 0U) {
        drop_thread(dead);              /* no parent waits for a thread */
        return;
    }
    notify_id = dead->notify_id;        /* kept: the descriptor may go */
    notify_signal = dead->notify_signal;
    dead->notify_id = 0U;
    if (dead->exit_status != 0U)
        Q9X_KPrintf("Q9X: process %u (%s) ended with status %u\n",
                    dead->id, dead->name, dead->exit_status);

    /* Step 1: release the resources. */
    Q9X_EventForget(dead);
    Q9X_EventProcessEnd(dead);          /* usemaphores: release, unlink */
    Q9X_SemaAbort(dead);
    Q9X_AlarmForget(dead->id);
    for (i = 0U; i < Q9X_PROC_TRAPS; ++i)
        Q9X_SvcTrapRelease(dead, i, 0); /* trap handlers and their memory */
    if (dead->memory != NULL)
        (void)Q9X_ArenaFree(&Q9X_g.arena, dead->memory, dead->memory_size);
    if (dead->kstack != NULL)
        (void)Q9X_ArenaFree(&Q9X_g.arena, dead->kstack, dead->kstack_size);
    q9_release_memory((Q9_Memory){&Q9X_g.arena,dead->blocks,Q9X_PROC_MEMBLOCKS,NULL});
    if (dead->module_entry != NULL)
        (void)Q9X_ModDirUnlink(&Q9X_g.moddir,
                               (Q9X_ModDirEntry *)dead->module_entry);
    for (i = 0U; i < Q9X_PROC_LIBS; ++i) {
        /* Subroutine libraries; their data went with the blocks above. */
        if (dead->libs[i] != NULL)
            (void)Q9X_ModDirUnlink(&Q9X_g.moddir,
                                   (Q9X_ModDirEntry *)dead->libs[i]);
        dead->libs[i] = NULL;
    }
    dead->memory = NULL;
    dead->kstack = NULL;
    --Q9X_g.forks;

    /* Nobody will wait for the departing process's children. */
    Q9_ProcessFamily family = {
        Q9X_g.procs.capacity, &Q9X_g.procs, reap_child_at, reap_orphan, reap_orphan_zombie
    };
    q9_process_orphan_children(&family, dead->id);

    /* Step 3: report to the parent or drop the descriptor. */
    parent = Q9X_ProcLookup(&Q9X_g.procs, dead->parent_id);
    if (parent == NULL || parent->state == Q9X_PROC_DEAD ||
        parent->state == Q9X_PROC_ZOMBIE) {
        free_descriptor(dead);
    } else if (parent->state == Q9X_PROC_WAITING &&
               (parent->wait_for == 0U || parent->wait_for == dead->id)) {
        finish_wait(parent->wait_block, dead);
        parent->wait_block = NULL;
        Q9X_SchedActivate(&Q9X_g.sched, parent);
    } else {
        dead->state = Q9X_PROC_ZOMBIE;
        os_sync(dead);
    }

    /* Step 4: the end signal asked for with service 93 operation 1 (last,
     * because it may end the receiver and reap again). */
    if (notify_id != 0U)
        (void)Q9X_TaskSend(notify_id, notify_signal, NULL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskWait
// Description:  Q$Wait: return ID and exit status of a terminated child. Without a terminated
//               child the caller is suspended until one ends (or a signal arrives, then the child
//               ID is 0). With a child ID only that child counts (service 93); a signal then ends
//               the wait with Q9_ERR_WAITSIG and the signal number in the block.
// Parameter:    uint8_t *block                   caller's parameter block (results in ARG0/ARG1)
//               uint32_t child_id                child to wait for, 0 = any
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_NOCHLD (no child at all) or
//                                                Q9_ERR_IPRCID (the given process is not a child
//                                                of the caller).
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskWait(uint8_t *block, uint32_t child_id)
{
    Q9X_Process *current = Q9X_g.sched.current;
    uint32_t children = 0U;
    uint16_t i;

    Q9X_TaskReap();                     /* turn a fresh corpse into a zombie */
    for (i = 0U; i < Q9X_g.procs.capacity; ++i) {
        Q9X_Process *child = &Q9X_g.procs.slots[i];

        if (child->state == Q9X_PROC_FREE || child->parent_id != current->id ||
            child->thread_of != 0U ||  /* threads are not children */
            (child_id != 0U && child->id != child_id))
            continue;
        if (child->state == Q9X_PROC_ZOMBIE) {
            finish_wait(block, child);
            return Q9_ERR_OK;
        }
        ++children;
    }
    if (children == 0U)
        return child_id != 0U ? Q9_ERR_IPRCID : Q9_ERR_NOCHLD;
    if (current == Q9X_g.sched.idle)
        return Q9_ERR_NOCHLD;

    current->state = Q9X_PROC_WAITING;
    current->wait_block = block;
    current->wait_for = child_id;
    Q9X_g.sched.resched = 1U;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     end_wait
// Description:  End a Q$Wait (or a wait for one child) without a child: ID 0; for a wait for one
//               child the result Q9_ERR_WAITSIG and the signal. The process is not activated here.
// Parameter:    Q9X_Process *target              target process
//               uint32_t signal                  signal code
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void end_wait(Q9X_Process *target, uint32_t signal)
{
    Q9X_PbPut32(target->wait_block, Q9X_WAIT_CHILD, 0U);
    Q9X_PbPut32(target->wait_block, Q9X_WAIT_STATUS, 0U);
    if (target->wait_for != 0U) {
        Q9X_PbPut32(target->wait_block, Q9X_PB_ERROR, Q9_ERR_WAITSIG);
        Q9X_PbPut32(target->wait_block, Q9X_WAITPID_SIGNAL, signal);
    }
    target->wait_block = NULL;
    target->wait_for = 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     abort_wait
// Description:  End the wait and put the process into the active queue.
// Parameter:    Q9X_Process *target              target process
//               uint32_t signal                  signal code
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void abort_wait(Q9X_Process *target, uint32_t signal)
{
    end_wait(target, signal);
    Q9X_SchedActivate(&Q9X_g.sched, target);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskActivate
// Description:  Put a process into the active queue whatever it waits for (Q$Aproc and the wake-up
//               signal): an event wait ends without error, a semaphore wait with Q9_ERR_WAITSIG
//               (the result the P operation sets before it sleeps), a Q$Wait with child ID 0, a
//               sleep early; a suspended process continues. A running or already active process is
//               left alone.
// Parameter:    Q9X_Process *target              process
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_TaskActivate(Q9X_Process *target)
{
    switch (target->state) {
    case Q9X_PROC_SLEEPING:
        if (target->ev_record != NULL) {
            Q9X_EventWake(target);      /* activates it */
            break;
        }
        Q9X_SemaAbort(target);
        (void)Q9X_SchedWake(&Q9X_g.sched, target);
        break;
    case Q9X_PROC_WAITING:
        abort_wait(target, Q9X_SIG_WAKE);
        break;
    case Q9X_PROC_SUSPENDED:
        Q9X_SchedActivate(&Q9X_g.sched, target);
        break;
    default:
        break;
    }
    os_sync(target);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskSuspend
// Description:  Q$Sspd: take a process out of every queue until Q$Aproc or a signal activates it
//               again. A wait it was in ends (event wait without error, semaphore wait with
//               Q9_ERR_WAITSIG, Q$Wait with child ID 0); the caller suspends itself with its own ID
//               or 0.
// Parameter:    Q9X_Process *target              process to suspend
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_IPRCID (system process, not
//                                                alive).
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskSuspend(Q9X_Process *target)
{
    Q9X_Sched *sched = &Q9X_g.sched;

    if (target == NULL || target == sched->idle)
        return Q9_ERR_IPRCID;
    switch (target->state) {
    case Q9X_PROC_RUNNING:
        sched->resched = 1U;
        break;
    case Q9X_PROC_ACTIVE:
        Q9X_SchedRemove(sched, target);
        break;
    case Q9X_PROC_SLEEPING:
        Q9X_EventForget(target);        /* its block already says 0 */
        Q9X_SemaAbort(target);
        Q9X_SchedRemove(sched, target);
        break;
    case Q9X_PROC_WAITING:
        end_wait(target, Q9X_SIG_WAKE);
        break;
    case Q9X_PROC_SUSPENDED:
        return Q9_ERR_OK;
    default:
        return Q9_ERR_IPRCID;
    }
    target->state = Q9X_PROC_SUSPENDED;
    os_sync(target);
    return Q9_ERR_OK;
}

/* ---- signals --------------------------------------------------------------- */

//-------------------------------------------------------------------------------------------------
// Function:     enter_intercept
// Description:  Redirect a process to its intercept routine: keep a copy of the interrupted frame,
//               then let the frame resume at the routine with EAX = signal code and EBX =
//               intercept data.
// Parameter:    Q9X_Process *process             receiver with an intercept routine
//               Q9X_TrapFrame *frame             trap frame the process will resume from
//               uint32_t signal                  signal code
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void enter_intercept(Q9X_Process *process, Q9X_TrapFrame *frame,
                            uint32_t signal)
{
    memcpy(process->icpt_saved, frame, frame_size(process));
    process->icpt_frame = frame;
    process->icpt_active = 1U;
    frame->eip = process->icpt_handler;
    frame->eax = signal;
    frame->ebx = process->icpt_data;
}

static void thread_end(Q9X_Process *thread, uint32_t status);

//-------------------------------------------------------------------------------------------------
// Function:     kill_process
// Description:  Terminate a process from outside (kill signal, or a signal without intercept
//               routine).
// Parameter:    Q9X_Process *target              process to end
//               uint32_t status                  its exit status
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void kill_process(Q9X_Process *target, uint32_t status)
{
    Q9X_Process *main = Q9X_TaskOwner(target);

    /* A thread ends alone; the main thread takes all threads with it. */
    if (main->threads != 0U) {
        if (target != main) {
            thread_end(target, status);
            return;
        }
        if (end_group(main, status))
            return;
    }
    if (target == Q9X_g.sched.current) {
        Q9X_TaskExitCurrent(status);
        return;
    }
    /* Not running: take it off its queue and release it immediately.
     * It is marked dead first, so it cannot be scheduled while the I/O
     * manager closes its paths (which may block the caller). */
    target->exit_status = status;
    Q9X_DebugProcessEnd(target);        /* its debugged processes */
    Q9X_SchedRemove(&Q9X_g.sched, target);
    Q9X_EventForget(target);
    Q9X_SemaAbort(target);
    Q9X_AlarmForget(target->id);
    target->exit_status = status;
    target->state = Q9X_PROC_DEAD;
    os_sync(target);
    (void)io_exit(target->id);
    Q9X_TaskReap();
    Q9X_g.reap_pending = target;
    Q9X_TaskReap();
}

//-------------------------------------------------------------------------------------------------
// Function:     interrupt_block
// Description:  End the sleep, event wait or Q$Wait of a receiver of a signal so that it can react
//               to it (Q$Wait reports child ID 0, an event wait fails with the signal).
// Parameter:    Q9X_Process *target              receiver of the signal
//               uint32_t signal                  the signal (0 for a kill)
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void interrupt_block(Q9X_Process *target, uint32_t signal)
{
    Q9X_EventAbort(target, signal);
    Q9X_SemaAbort(target);
    if (target->state == Q9X_PROC_SLEEPING) {
        (void)Q9X_SchedWake(&Q9X_g.sched, target);
    } else if (target->state == Q9X_PROC_WAITING) {
        abort_wait(target, signal);
    } else if (target->state == Q9X_PROC_SUSPENDED) {
        Q9X_SchedActivate(&Q9X_g.sched, target);    /* any signal activates */
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskSignalSlots
// Description:  Size of the signal queue of a process: set with Q$Sigrs, otherwise the value of
//               the init module (the default), otherwise Q9X_SIG_QUEUE.
// Parameter:    const Q9X_Process *p             process
// Return:       uint32_t                         Number of signals the queue holds.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskSignalSlots(const Q9X_Process *p)
{
    uint32_t slots = p->sig_slots;

    if (slots == 0U)
        slots = Q9X_g.init.max_signals;
    if (slots == 0U)
        slots = Q9X_SIG_QUEUE;
    return slots > Q9X_SIG_QUEUE_MAX ? Q9X_SIG_QUEUE_MAX : slots;
}

//-------------------------------------------------------------------------------------------------
// Function:     queue_signal
// Description:  Queue a signal for later delivery; Q9_ERR_USIGP when the queue is full. One slot
//               stays reserved for the signals below 32.
// Parameter:    Q9X_Process *target              target process
//               uint32_t signal                  signal code
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_USIGP
//-------------------------------------------------------------------------------------------------
static uint32_t queue_signal(Q9X_Process *target, uint32_t signal)
{
    return q9_signal_push(&target->signal_queue, target->signals, Q9X_SIG_QUEUE_MAX,
                          Q9X_TaskSignalSlots(target), signal, Q9_SIGNAL_RESERVE_ALWAYS);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskSignalResize
// Description:  Q$Sigrs: change the size of the caller's signal queue. 0 is refused, and so is a
//               smaller queue while signals are pending; more than Q9X_SIG_QUEUE_MAX gives "no
//               RAM".
// Parameter:    uint32_t signals                 new size
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_PARAM or Q9_ERR_NORAM.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskSignalResize(uint32_t signals)
{
    Q9X_Process *current = Q9X_g.sched.current;

    if (signals == 0U ||
        (signals < Q9X_TaskSignalSlots(current) && current->signal_queue.count != 0U))
        return Q9_ERR_PARAM;
    if (signals > Q9X_SIG_QUEUE_MAX)
        return Q9_ERR_NORAM;
    current->sig_slots = (uint16_t)signals;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskClearSignals
// Description:  Q$Clrsigs: drop the pending signals of a process (and a pending wake-up mark).
// Parameter:    uint32_t process_id              process
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_IPRCID.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskClearSignals(uint32_t process_id)
{
    Q9X_Process *target = process_id == 0U || process_id > Q9X_PID_MAX
        ? NULL : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)process_id);

    if (target == NULL || target->state == Q9X_PROC_FREE)
        return Q9_ERR_IPRCID;
    target->signal_queue = (Q9_SignalQueue){0};
    target->wake_pending = 0U;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     dequeue_signal
// Description:  Take the oldest queued signal.
// Parameter:    Q9X_Process *process             process
// Return:       uint32_t                         signal code
//-------------------------------------------------------------------------------------------------
static uint32_t dequeue_signal(Q9X_Process *process)
{
    return q9_signal_pop(&process->signal_queue, process->signals, Q9X_SIG_QUEUE_MAX);
}

//-------------------------------------------------------------------------------------------------
// Function:     in_system_state
// Description:  Tell whether a signal receiver is executing a service (system state): then its
//               saved frame is not its own code and the signal must wait until the service is
//               done. That includes a service it entered through the service entry of the
//               system globals (no INT, Q9X_Process.sys_calls > 0).
// Parameter:    const Q9X_Process *target        receiver
//               const Q9X_TrapFrame *frame       trap frame of the caller of Q$Send
// Return:       int                              Non-zero when the receiver is in system state.
//-------------------------------------------------------------------------------------------------
static int in_system_state(const Q9X_Process *target,
                           const Q9X_TrapFrame *frame)
{
    if (target->sys_calls != 0U)
        return 1;
    if (target == Q9X_g.sched.current)
        return frame == NULL || frame->vector == Q9X_FRAME_SYNTHETIC ||
               Q9X_g.isr_depth > 1U;
    return target->isr_depth > 1U;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskSend
// Description:  Q$Send. QSig$Wake only ends a sleep. QSig$Kill, and any signal sent to a process
//               without intercept routine, terminates the receiver. Otherwise the intercept
//               routine is entered (or the signal is queued while the routine is still running)
//               and a sleeping or waiting receiver is activated. A receiver in system state
//               (blocked inside a service) is not touched: the kill or the signal is kept pending,
//               its sleep or wait ends, and the kernel acts once it returns to its own code.
// Parameter:    uint16_t process_id              receiver
//               uint32_t signal                  signal code
//               Q9X_TrapFrame *frame             trap frame of the caller (needed for a signal to
//                                                self)
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_IPRCID or Q9_ERR_USIGP.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskSend(uint16_t process_id, uint32_t signal,
                      Q9X_TrapFrame *frame)
{
    Q9X_Process *target = Q9X_ProcLookup(&Q9X_g.procs, process_id);
    int kill;
    uint32_t error;

    if (target == NULL || target == Q9X_g.sched.idle ||
        target->state == Q9X_PROC_DEAD || target->state == Q9X_PROC_ZOMBIE)
        return Q9_ERR_IPRCID;

    if (target->debugger_id != 0U &&
        Q9X_DebugSignal(target, signal, signal == Q9X_SIG_KILL ||
                                        target->icpt_handler == 0U))
        return Q9_ERR_OK;                /* a debugged process stops instead */
    if (signal != Q9X_SIG_WAKE && target->sleep_block != NULL)
        target->sleep_signal = signal;  /* reported by its Q$Sleep */
    if (signal == Q9X_SIG_WAKE) {
        /* The wake-up signal is not queued: it
         * activates a waiting process whatever it waits for (see
         * Q9X_TaskActivate); a process that is running or ready keeps it
         * as a mark that ends its next sleep or event wait at once. */
        if (target->state == Q9X_PROC_SLEEPING ||
            target->state == Q9X_PROC_WAITING ||
            target->state == Q9X_PROC_SUSPENDED)
            Q9X_TaskActivate(target);
        else
            target->wake_pending = 1U;
        return Q9_ERR_OK;
    }
    kill = signal == Q9X_SIG_KILL || target->icpt_handler == 0U;

    if (in_system_state(target, frame)) {
        if (kill) {
            target->kill_pending = 1U;
            target->kill_status = signal == Q9X_SIG_KILL ? Q9_ERR_PRCABT : signal;
        } else {
            error = queue_signal(target, signal);
            if (error != Q9_ERR_OK)
                return error;
        }
        interrupt_block(target, kill ? Q9X_SIG_KILL : signal);
        return Q9_ERR_OK;
    }

    if (kill) {
        kill_process(target, signal == Q9X_SIG_KILL ? Q9_ERR_PRCABT : signal);
        return Q9_ERR_OK;
    }

    /* Intercept routine busy or signals masked: hold the signal until
     * Q$RTE or Q$Sigmask lets it through. */
    if (target->icpt_active || target->sig_mask != 0U)
        return queue_signal(target, signal);

    enter_intercept(target,
                    target == Q9X_g.sched.current
                        ? frame : (Q9X_TrapFrame *)target->saved_frame,
                    signal);
    interrupt_block(target, signal);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskUserReturn
// Description:  Called by the dispatcher when the current process is about to resume its own code
//               (outermost dispatch level), still on its own stack: a kill that arrived while it
//               was in system state ends it now; a queued signal enters the intercept routine (or
//               ends the process when the routine has been removed meanwhile).
// Parameter:    Q9X_TrapFrame *frame             frame the current process resumes
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_TaskUserReturn(Q9X_TrapFrame *frame)
{
    Q9X_Process *current = Q9X_g.sched.current;

    if (current == NULL || current == Q9X_g.sched.idle ||
        current->state == Q9X_PROC_DEAD)
        return;
    if (Q9X_DebugUserReturn() || current->state == Q9X_PROC_DEBUG)
        return;                         /* stopped for its debugger: signals
                                           wait until it runs again */
    if (current->kill_pending) {
        current->kill_pending = 0U;
        Q9X_TaskExitCurrent(current->kill_status);
        return;
    }
    if (current->signal_queue.count != 0U && !current->icpt_active &&
        current->sig_mask == 0U) {
        uint32_t signal = dequeue_signal(current);

        if (current->icpt_handler == 0U)
            Q9X_TaskExitCurrent(signal);
        else
            enter_intercept(current, frame, signal);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskIntercept
// Description:  Q$Icpt: set (or with handler 0 remove) the intercept routine.
// Parameter:    uint32_t handler                 address of the routine
//               uint32_t data                    value passed to it in EBX
// Return:       uint32_t                         Q9_ERR_OK.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskIntercept(uint32_t handler, uint32_t data)
{
    Q9X_Process *current = Q9X_g.sched.current;

    current->icpt_handler = handler;
    current->icpt_data = data;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskReturnFromIntercept
// Description:  Q$RTE: restore the context that was interrupted by the signal and resume it; a
//               queued signal re-enters the routine first. The restored frame may overlap the
//               caller's parameter block, so no status is written back.
// Parameter:    void                             no parameter
// Return:       uint32_t                         Q9X_SVC_NO_STATUS, or Q9_ERR_PARAM outside an
//                                                intercept routine.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskReturnFromIntercept(void)
{
    Q9X_Process *current = Q9X_g.sched.current;
    Q9X_TrapFrame *frame = (Q9X_TrapFrame *)current->icpt_frame;

    if (!current->icpt_active)
        return Q9_ERR_PARAM;
    memcpy(frame, current->icpt_saved, frame_size(current));
    current->icpt_active = 0U;

    if (current->signal_queue.count != 0U && current->icpt_handler != 0U &&
        current->sig_mask == 0U)
        enter_intercept(current, frame, dequeue_signal(current));
    Q9X_g.frame_override = frame;       /* resume this frame, not the INT */
    return Q9X_SVC_NO_STATUS;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskSignalMask
// Description:  Q$Sigmask: 0 clears the mask level, 1 raises it, -1 lowers it (not below 0). While
//               the level is above 0 signals are queued; queued ones are delivered once it is 0
//               again and the process returns to its own code. The level is also kept in the
//               descriptor.
// Parameter:    uint32_t mode                    0, 1 or 0xFFFFFFFF
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_PARAM.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskSignalMask(uint32_t mode)
{
    Q9X_Process *current = Q9X_g.sched.current;

    uint32_t level = current->sig_mask;
    uint32_t error = q9_signal_mask(&level, mode, UINT16_MAX, 1);
    if (error) return error;
    current->sig_mask = (uint16_t)level;
    if (current->os_desc != NULL)
        Q9X_PbPut16(current->os_desc, Q9X_OD_SIG_MASK, current->sig_mask);
    return Q9_ERR_OK;
}

/* ---- end notification, allocated descriptors -------------------------------- */

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskChildNotify
// Description:  Service 93 operation 1: send the caller the given signal when the child ends (at
//               once when it has ended already); only one process may ask per child (QErr$Permit
//               otherwise). Operation 2 withdraws the request of the caller (QErr$Permit when it
//               is not the caller's).
// Parameter:    uint32_t child_id                child of the caller (of its process for a thread)
//               uint32_t operation               1 or 2
//               uint32_t signal                  signal for operation 1
//               Q9X_TrapFrame *frame             register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_IPRCID (no such child),
//                                                Q9_ERR_PERMIT or the error of sending the signal.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskChildNotify(uint32_t child_id, uint32_t operation,
                             uint32_t signal, Q9X_TrapFrame *frame)
{
    Q9X_Process *current = Q9X_g.sched.current;
    Q9X_Process *child;

    child = child_id == 0U || child_id > Q9X_PID_MAX
                ? NULL : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)child_id);
    if (child == NULL || child->state == Q9X_PROC_FREE ||
        child->thread_of != 0U ||
        child->parent_id != Q9X_TaskOwner(current)->id)
        return Q9_ERR_IPRCID;
    if (operation == 2U) {
        if (child->notify_id != current->id)
            return Q9_ERR_PERMIT;
        child->notify_id = 0U;
        child->notify_signal = 0U;
        return Q9_ERR_OK;
    }
    if (child->notify_id != 0U)
        return Q9_ERR_PERMIT;
    if (child->state == Q9X_PROC_DEAD || child->state == Q9X_PROC_ZOMBIE)
        return Q9X_TaskSend(current->id, signal, frame);
    child->notify_id = current->id;
    child->notify_signal = signal;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskAllocDesc
// Description:  Q$Allprc: allocate a process descriptor with process data and an entry in the
//               process table; it never runs (state ALLOCATED) until Q$Retpd returns it.
// Parameter:    uint16_t *process_id             receives the ID
//               uint8_t **descriptor             receives the descriptor in the Q9 layout
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_PRCFUL or Q9_ERR_MEMFUL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskAllocDesc(uint16_t *process_id, uint8_t **descriptor)
{
    Q9X_Process *p = NULL;
    uint32_t error = Q9X_ProcAlloc(&Q9X_g.procs, &p);

    if (error != Q9_ERR_OK)
        return error;
    p->state = Q9X_PROC_ALLOCATED;
    p->name = "allocated";
    if (os_view_create(p) != Q9_ERR_OK) {
        free_descriptor(p);
        return Q9_ERR_MEMFUL;
    }
    *process_id = p->id;
    *descriptor = p->os_desc;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskReturnDesc
// Description:  Q$Retpd: release a descriptor allocated with Q$Allprc. [PROVISIONAL] Only
//               descriptors allocated this way are accepted.
// Parameter:    uint32_t process_id              ID from Q$Allprc
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_IPRCID.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskReturnDesc(uint32_t process_id)
{
    Q9X_Process *p = process_id > Q9X_PID_MAX
                         ? NULL : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)process_id);

    if (p == NULL || p->state != Q9X_PROC_ALLOCATED)
        return Q9_ERR_IPRCID;
    free_descriptor(p);
    return Q9_ERR_OK;
}

/* ---- threads --------------------------------------------------------------- */

/*
 * Threads as in Q9 (services 25, 30 and 42): a thread is a
 * descriptor of its own (ID, kernel stack, register frame, signals) that
 * shares the process data, memory, module and I/O paths of its main
 * process. The main process counts the live threads including itself.
 * Q$Exit of any thread ends the whole process; ending the last thread
 * ends the process with status 0. [PROVISIONAL] A thread's exit status is
 * not kept for anybody (it should be kept until the thread is detached).
 */

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskOwner
// Description:  Main process of a thread (the process itself for anything else).
// Parameter:    Q9X_Process *process             process
// Return:       Q9X_Process *                    main process
//-------------------------------------------------------------------------------------------------
Q9X_Process *Q9X_TaskOwner(Q9X_Process *process)
{
    Q9X_Process *main;

    if (process == NULL || process->thread_of == 0U)
        return process;
    main = Q9X_ProcLookup(&Q9X_g.procs, process->thread_of);
    return main != NULL ? main : process;
}

//-------------------------------------------------------------------------------------------------
// Function:     leave_data
// Description:  A thread stops using the shared process data (before the main process releases
//               it).
// Parameter:    Q9X_Process *thread              thread
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void leave_data(Q9X_Process *thread)
{
    if (thread->os_data == NULL)
        return;
    Q9X_MdNodeUseDir((uint8_t *)Q9X_PbGet32(thread->os_data, Q9X_PDA_EXEC_DIR),
                     -1);
    Q9X_MdNodeUseDir((uint8_t *)Q9X_PbGet32(thread->os_data, Q9X_PDA_DATA_DIR),
                     -1);
    thread->os_data = NULL;
}

//-------------------------------------------------------------------------------------------------
// Function:     drop_thread
// Description:  Release a thread that does not run: off all queues, its kernel stack, its own
//               stack and its descriptor.
// Parameter:    Q9X_Process *thread              thread descriptor (not the current process)
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void drop_thread(Q9X_Process *thread)
{
    uint16_t i;

    if (Q9X_g.reap_pending == thread)
        Q9X_g.reap_pending = NULL;
    Q9X_SchedRemove(&Q9X_g.sched, thread);
    Q9X_EventForget(thread);
    Q9X_EventProcessEnd(thread);
    Q9X_SemaAbort(thread);
    Q9X_AlarmForget(thread->id);
    for (i = 0U; i < Q9X_PROC_TRAPS; ++i)
        Q9X_SvcTrapRelease(thread, i, 0);
    if (thread->kstack != NULL)
        (void)Q9X_ArenaFree(&Q9X_g.arena, thread->kstack, thread->kstack_size);
    if (thread->thread_stack != NULL)
        (void)Q9X_ArenaFree(&Q9X_g.arena, thread->thread_stack,
                            thread->thread_stack_size);
    thread->kstack = NULL;
    thread->thread_stack = NULL;
    --Q9X_g.forks;
    free_descriptor(thread);
}

//-------------------------------------------------------------------------------------------------
// Function:     end_group
// Description:  The process of main ends: release all its other threads. When the caller is one of
//               these threads, it also ends the main process (and itself) here.
// Parameter:    Q9X_Process *main                main process with threads
//               uint32_t status                  exit status of the process
// Return:       int                              1 when the main process was ended here, 0 when
//                                                the caller still has to end it the usual way.
//-------------------------------------------------------------------------------------------------
static int end_group(Q9X_Process *main, uint32_t status)
{
    Q9X_Process *current = Q9X_g.sched.current;
    uint16_t i;

    for (i = 0U; i < Q9X_g.procs.capacity; ++i) {
        Q9X_Process *thread = &Q9X_g.procs.slots[i];

        if (thread->state != Q9X_PROC_FREE && thread->thread_of == main->id &&
            thread != current)
            drop_thread(thread);
    }
    main->threads = 0U;
    if (current->thread_of != main->id)
        return 0;
    leave_data(current);
    kill_process(main, status);
    current->exit_status = status;
    current->state = Q9X_PROC_DEAD;
    os_sync(current);
    Q9X_g.sched.resched = 1U;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     thread_end
// Description:  End one thread (thread exit or a kill signal for it). The main thread keeps the
//               process resources while others run. With the last thread the process ends with
//               status 0.
// Parameter:    Q9X_Process *thread              ending thread (or main process with threads)
//               uint32_t status                  its exit status
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void thread_end(Q9X_Process *thread, uint32_t status)
{
    Q9X_Process *main = Q9X_TaskOwner(thread);
    Q9X_Process *current = Q9X_g.sched.current;

    thread->thread_flags |= Q9X_THREAD_ENDED;
    thread->exit_status = status;
    if (main->threads > 1U) {
        --main->threads;
        if (thread == main) {
            Q9X_SchedRemove(&Q9X_g.sched, main);
            main->state = Q9X_PROC_THREADEND;
            os_sync(main);
            Q9X_g.sched.resched = 1U;
        } else if (thread == current) {
            thread->state = Q9X_PROC_DEAD;
            os_sync(thread);
            Q9X_g.sched.resched = 1U;
        } else {
            drop_thread(thread);
        }
        return;
    }
    main->threads = 0U;
    if (thread == main) {
        if (main == current)
            Q9X_TaskExitCurrent(0U);
        else
            kill_process(main, 0U);
        return;
    }
    if (thread == current) {
        leave_data(thread);
        kill_process(main, 0U);
        thread->state = Q9X_PROC_DEAD;
        os_sync(thread);
        Q9X_g.sched.resched = 1U;
    } else {
        drop_thread(thread);
        kill_process(main, 0U);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskThreadCreate
// Description:  Service 25: start a thread of the calling process at the given entry with EAX =
//               argument, EBX = the process's static data (with the module's bias) and ESP = the
//               given stack top. From block edition 2 on a stack size makes the kernel allocate
//               the stack (top and usable size are reported back). The thread gets the caller's
//               priority unless one is given, and the word at the given address is exchanged for
//               it at every switch.
// Parameter:    uint8_t *block                   parameter block (Q9X_THC_*)
//               uint32_t edition                 edition of the block
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_IPRCID (system process),
//                                                Q9_ERR_PARAM (no stack), Q9_ERR_PRCFUL or
//                                                Q9_ERR_MEMFUL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskThreadCreate(uint8_t *block, uint32_t edition)
{
    Q9X_Process *caller = Q9X_g.sched.current;
    Q9X_Process *main = Q9X_TaskOwner(caller);
    Q9X_Process *thread = NULL;
    uint16_t priority = (uint16_t)Q9X_PbGet32(block, Q9X_THC_PRIORITY);
    uint32_t tls = Q9X_PbGet32(block, Q9X_THC_TLS);
    uint32_t top = Q9X_PbGet32(block, Q9X_THC_STACK);
    void *stack = NULL;
    size_t stack_size = 0U;
    void *kstack = NULL;
    size_t kstack_size = Q9X_CFG_KSTACK_SIZE;
    uint32_t statics;
    uint32_t error = Q9_ERR_OK;

    if (caller == Q9X_g.sched.idle || main->os_data == NULL ||
        main->module_entry == NULL)
        return Q9_ERR_IPRCID;
    if (main->threads >= Q9X_THREAD_MAX)
        return Q9_ERR_PRCFUL;
    Q9X_TaskReap();                     /* release a pending dead process first */
    // Edition 2 with a stack size: the kernel allocates the user stack itself.
    if (edition >= 2U && Q9X_PbGet32(block, Q9X_THC_STKSIZE) != 0U) {
        stack_size = Q9X_PbGet32(block, Q9X_THC_STKSIZE);
        error = Q9X_ArenaAlloc(&Q9X_g.arena, &stack_size, &stack);
        if (error != Q9_ERR_OK)
            return error;
        top = ((uint32_t)stack + (uint32_t)stack_size) & ~3U;
        Q9X_PbPut32(block, Q9X_THC_STACK, top);
        Q9X_PbPut32(block, Q9X_THC_STKSIZE, top - (uint32_t)stack);
    }
    // Collect the resources in order; on the first failure release what was taken.
    // A thread in user state needs its own kernel stack for service calls and interrupts.
    if (top == 0U)
        error = Q9_ERR_PARAM;
    if (error == Q9_ERR_OK && caller->user_state)
        error = Q9X_ArenaAlloc(&Q9X_g.arena, &kstack_size, &kstack);
    if (error == Q9_ERR_OK)
        error = Q9X_ProcAlloc(&Q9X_g.procs, &thread);
    if (error == Q9_ERR_OK) {
        thread->os_desc = Q9X_KAlloc(Q9X_OD_SIZE);
        if (thread->os_desc == NULL) {
            (void)Q9X_ProcFree(&Q9X_g.procs, thread);
            error = Q9_ERR_MEMFUL;
        }
    }
    if (error != Q9_ERR_OK) {
        if (kstack != NULL)
            (void)Q9X_ArenaFree(&Q9X_g.arena, kstack, kstack_size);
        if (stack != NULL)
            (void)Q9X_ArenaFree(&Q9X_g.arena, stack, stack_size);
        return error;
    }

    // The thread runs as a process of its own that shares the data of the main process.
    thread->priority = priority != 0U ? priority : caller->priority;
    thread->parent_id = main->id;
    thread->user_state = caller->user_state;
    thread->kstack = kstack;
    thread->kstack_size = kstack != NULL ? kstack_size : 0U;
    if (kstack != NULL)
        *(uint32_t *)kstack = KSTACK_GUARD;
    thread->name = main->name;
    thread->thread_of = main->id;
    thread->thread_flags = (Q9X_PbGet32(block, Q9X_THC_FLAGS) & 1U) != 0U
                               ? Q9X_THREAD_DETACHED : 0U;
    thread->thread_stack = stack;
    thread->thread_stack_size = stack_size;
    thread->tls_ptr = tls;
    thread->tls_value = tls != 0U ? *(const uint32_t *)tls : 0U;

    /* Own descriptor, shared process data (its directories counted). */
    thread->os_data = main->os_data;
    Q9X_PbPut32(thread->os_desc, Q9X_OD_ID, thread->id);
    Q9X_PbPut32(thread->os_desc, Q9X_OD_PARENT, main->id);
    Q9X_PbPut32(thread->os_desc, Q9X_OD_DATA, (uint32_t)main->os_data);
    Q9X_PbPut32(thread->os_desc, Q9X_OD_START,
                Q9X_PbGet32(Q9X_g.os_globals, Q9X_OG_SECONDS));
    Q9X_PbPut32(thread->os_desc, Q9X_OD_START_TICKS, Q9X_g.sched.ticks);
    Q9X_MdNodeUseDir((uint8_t *)Q9X_PbGet32(main->os_data, Q9X_PDA_EXEC_DIR), 1);
    Q9X_MdNodeUseDir((uint8_t *)Q9X_PbGet32(main->os_data, Q9X_PDA_DATA_DIR), 1);
    proc_table_set(thread->id, thread->os_desc);

    // EBX of the new thread: static data of the process plus the data bias of its module.
    statics = Q9X_PbGet32(main->os_data, Q9X_PDA_STATICS) +
              Q9X_PbGet32(((const Q9X_ModDirEntry *)main->module_entry)->module,
                          Q9X_MH_DBIAS);
    build_frame(thread, Q9X_PbGet32(block, Q9X_THC_ENTRY),
                Q9X_PbGet32(block, Q9X_THC_ARG), statics, top);
    if (main->threads == 0U)
        main->threads = 1U;             /* the main thread itself */
    ++main->threads;
    ++Q9X_g.forks;
    Q9X_PbPut32(main->os_data, Q9X_PDA_THREADS, main->threads);
    Q9X_PbPut32(block, Q9X_THC_ID, thread->id);
    Q9X_SchedActivate(&Q9X_g.sched, thread);
    os_sync(thread);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskThreadExit
// Description:  Service 30: end the calling thread. Only a process that has created threads (or
//               one of its threads) may call it (QErr$Permit otherwise).
// Parameter:    uint32_t status                  exit status of the thread
// Return:       uint32_t                         Q9_ERR_OK (the caller does not run again) or
//                                                Q9_ERR_PERMIT.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskThreadExit(uint32_t status)
{
    Q9X_Process *current = Q9X_g.sched.current;
    Q9X_Process *main = Q9X_TaskOwner(current);

    if (main->threads == 0U)
        return Q9_ERR_PERMIT;
    thread_end(current, status);
    if (main->os_data != NULL && main->state != Q9X_PROC_DEAD &&
        main->state != Q9X_PROC_FREE && main->state != Q9X_PROC_ZOMBIE)
        Q9X_PbPut32(main->os_data, Q9X_PDA_THREADS, main->threads);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskThreadControl
// Description:  Service 42: operation 1 detaches a thread (a second time Q9_ERR_TSTATE), operation
//               2 names the word exchanged for a thread at every switch (0 = none). The thread must
//               belong to the caller's process.
// Parameter:    uint32_t operation               1 or 2
//               uint32_t thread_id               thread (or main process) ID
//               uint32_t pointer                 operation 2: address of the word
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_PERMIT (no threads),
//                                                Q9_ERR_IPRCID, Q9_ERR_TSTATE or Q9_ERR_UNKSVC
//                                                (other operation).
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskThreadControl(uint32_t operation, uint32_t thread_id,
                               uint32_t pointer)
{
    Q9X_Process *main = Q9X_TaskOwner(Q9X_g.sched.current);
    Q9X_Process *target;

    if (main->threads == 0U)
        return Q9_ERR_PERMIT;
    if (operation != 1U && operation != 2U)
        return Q9_ERR_UNKSVC;
    target = thread_id > Q9X_PID_MAX ? NULL
                                 : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)thread_id);
    if (target == NULL || target->state == Q9X_PROC_FREE ||
        Q9X_TaskOwner(target) != main)
        return Q9_ERR_IPRCID;
    if (operation == 2U) {
        target->tls_ptr = pointer;
        target->tls_value = pointer != 0U ? *(const uint32_t *)pointer : 0U;
        return Q9_ERR_OK;
    }
    if ((target->thread_flags & Q9X_THREAD_DETACHED) != 0U)
        return Q9_ERR_TSTATE;
    target->thread_flags |= Q9X_THREAD_DETACHED;
    return Q9_ERR_OK;
}

/* ---- helpers for the debugger interface (q9k_debug.c) ------------------ */

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskUserFrame
// Description:  Register frame of a process at its own code: user state enters the kernel
//               always at the top of its kernel stack.
//               at the top of its kernel stack, so its frame lies there.
// Parameter:    Q9X_Process *p                   process
// Return:       Q9X_TrapFrame *                  register frame
//-------------------------------------------------------------------------------------------------
Q9X_TrapFrame *Q9X_TaskUserFrame(Q9X_Process *p)
{
    if (!p->user_state || p->kstack == NULL)
        return (Q9X_TrapFrame *)p->saved_frame;
    return (Q9X_TrapFrame *)((uint8_t *)p->kstack + p->kstack_size
                             - sizeof(Q9X_TrapFrame));
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskKill
// Description:  End another process from outside (as a kill signal does).
// Parameter:    Q9X_Process *target              target process
//               uint32_t status                  exit status
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_TaskKill(Q9X_Process *target, uint32_t status)
{
    kill_process(target, status);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskCollect
// Description:  Free the zombie of a child of the given parent without Q$Wait.
// Parameter:    Q9X_Process *child               child process
//               uint16_t parent_id               parent process ID
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_TaskCollect(Q9X_Process *child, uint16_t parent_id)
{
    if (child->state == Q9X_PROC_ZOMBIE && child->parent_id == parent_id)
        free_descriptor(child);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskQueueSignal
// Description:  Queue a signal for later delivery (Q9_ERR_USIGP when full).
// Parameter:    Q9X_Process *target              target process
//               uint32_t signal                  signal code
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_USIGP
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_TaskQueueSignal(Q9X_Process *target, uint32_t signal)
{
    return queue_signal(target, signal);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskInterrupt
// Description:  End the wait of a process as a signal does.
// Parameter:    Q9X_Process *target              target process
//               uint32_t signal                  signal code
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_TaskInterrupt(Q9X_Process *target, uint32_t signal)
{
    interrupt_block(target, signal);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TaskSync
// Description:  Copy the scheduling state into the Q9 descriptor.
// Parameter:    const Q9X_Process *p             process
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_TaskSync(const Q9X_Process *p)
{
    os_sync(p);
}
