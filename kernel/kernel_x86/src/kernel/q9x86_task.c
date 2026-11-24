/*
 * File:        q9x86_task.c
 * Description: x86 process glue. A process switch is done by returning
 *              another process's saved trap frame from the interrupt
 *              dispatcher. Supervisor-state modules run in ring 0 on
 *              their own stack; all other modules run in ring 3 with a
 *              separate kernel stack. Also: exit/wait and signals.
 * Owner:       afoe
 * Version:     0.4.0
 * Date:        2026-11-15
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 *   2    2026-11-14  fbl   User state (ring 3) with kernel stack, parent/
 *                          child bookkeeping with Q$Wait, signals with
 *                          intercept routine (Q$Send, Q$Icpt, Q$RTE).
 *   3    2026-11-14  fbl   Reap returns leftover Q$SRqMem blocks.
 *   4    2026-11-15  fbl   Fork takes module type and extra memory;
 *                          Q$Wait results at the Q9 block offsets.
 *   5    2026-11-15  fbl   Process start as on Q9/x86: fork parameter
 *                          record and parameter copy at the top of the
 *                          memory, EAX/EBX/ESP set, no
 *                          return address for module processes.
 *   6    2026-11-15  fbl   Trap frame in the Q9 layout; current
 *                          process published in the system globals.
 *   7    2026-11-15  fbl   Descriptor and process data in the Q9
 *                          layout per process, Q9 process table,
 *                          Q$Iofork at fork and Q$Ioexit at exit/kill.
 *   8    2026-11-15  fbl   Blocking in system state: nesting depth per
 *                          process; kill and signals for a process in
 *                          system state stay pending until it returns to
 *                          its own code (Q9X_TaskUserReturn).
 *   9    2026-11-15  fbl   Signals end event waits; terminated processes
 *                          leave event queues; subroutine libraries are
 *                          unlinked at the end.
 *   10   2026-11-15  fbl   Q9X_TaskForkModule split off Q9X_TaskFork;
 *                          start time, memory table and module
 *                          directories in the process data; alarms of an
 *                          ending process are deleted; Q9X_TaskChain,
 *                          image helpers shared by fork and chain; a freed
 *                          descriptor leaves any lock waiter ring; signal
 *                          mask level (Q$Sigmask); exceptions go to the
 *                          routines set with Q$Strap.
 *   11   2026-11-16  fbl   Signals and the end of a process end a
 *                          semaphore wait; kernel stack 16 KiB with an
 *                          overflow guard word.
 *   12   2026-11-17  fbl   Trap handlers are released at the end of a
 *                          process and at a chain; static storage pointer
 *                          in the process data.
 *   13   2026-11-17  fbl   The wake-up signal ends a Q$Wait and is kept
 *                          as a mark by a process that is not blocked;
 *                          waiting for one given child (service 93);
 *                          usemaphores of an ending process are released.
 *   14   2026-11-17  fbl   Module directories are inherited from the
 *                          parent; the running process selects the search
 *                          directories.
 *   15   2026-11-17  fbl   Threads (services 25, 30, 42): shared process
 *                          data, exchanged word at switches, end of a
 *                          thread and of the whole process.
 *   16   2026-11-17  fbl   End signal of a child (service 93 operations
 *                          1/2); descriptors from Q$Allprc/Q$Retpd.
 *   17   2026-11-24  fbl   The wake-up signal, Q$Aproc
 *                          and any other signal activate a process whatever
 *                          it waits for (event, semaphore, suspension);
 *                          suspending (Q$Sspd); signal queue size from the
 *                          init module, changeable (Q$Sigrs); clearing the
 *                          queue (Q$Clrsigs). Q$Sleep reports the time
 *                          left and the signal when the sleeper resumes.
 *                          Hooks of the debugger interface (fork, switch,
 *                          fault, signals, return to user code, end).
 */

#include "q9x86_task.h"
#include "q9x86_alarm.h"
#include "q9x86_console.h"
#include "q9x86_debug.h"
#include "q9x86_errno.h"
#include "q9x86_event.h"
#include "q9x86_lock.h"
#include "q9x86_mdnode.h"
#include "q9x86_osproc.h"
#include "q9x86_sema.h"
#include "q9x86_string.h"
#include "q9x86_sysglob.h"

#define MOD_ATTR_SUPSTAT 0x20U      /* module attribute: supervisor state */
/* Ring 0 stack of a user-state process (16 KiB); file managers such as
 * SPF nest deeply and need that much. */
#define KSTACK_SIZE      0x4000U
#define KSTACK_GUARD     0x51394B53U /* lowest word of a kernel stack */
#define FORK_PARAM_LIMIT 0x00100000U /* largest parameter area (1 MiB) */

/* Size of the trap frame the CPU/stubs build for this process. */
static size_t frame_size(const Q9X_Process *process)
{
    return process->user_state ? sizeof(Q9X_TrapFrame)
                               : Q9X_TRAPFRAME_KERNEL_SIZE;
}

/*
 * build_frame
 * Prepare the first register image of a new process. All registers
 * start at 0 except EAX, EBX, EIP, ESP, the segment
 * registers and EFLAGS (interrupts enabled, ID flag set). The image lies
 * directly below the initial stack pointer (ring 0) or at the top of the
 * kernel stack (ring 3, with user ESP/SS).
 *
 * Parameters:
 *   process       - descriptor with memory (and kstack) already assigned
 *   eip           - entry address
 *   eax, ebx      - initial register values
 *   stack_pointer - value of ESP when the process starts
 * Returns:
 *   Nothing; process->saved_frame is set.
 */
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
    frame->eip = eip;
    frame->cs = process->user_state ? Q9X_SEL_UCODE : Q9X_SEL_KCODE;
    frame->eflags = Q9X_EFLAGS_BASE | Q9X_EFLAGS_IF | Q9X_EFLAGS_ID;
    if (process->user_state) {
        frame->user_esp = stack_pointer;
        frame->user_ss = Q9X_SEL_UDATA;
    }
    process->saved_frame = frame;
    process->isr_depth = 1U;            /* resumed like an interrupted process */
}

/* ---- Q9 view of a process -------------------------------------------- */

/* Enter (or with NULL clear) a descriptor in the Q9 process table. */
static void proc_table_set(uint16_t id, const uint8_t *desc)
{
    if (Q9X_g.os_proc_table != NULL && id != 0U && id <= Q9X_g.procs.capacity)
        Q9X_PbPut32(Q9X_g.os_proc_table, 4U * (uint32_t)id, (uint32_t)desc);
}

/*
 * os_sync
 * Copy the scheduling state of a process into its Q9 descriptor
 * (priority, age, scheduling constant, state flags, queue character)
 * and the exit status into its process data.
 *
 * Parameters:
 *   p - process with Q9 view
 * Returns:
 *   Nothing.
 */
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

/*
 * os_view_create
 * Allocate the descriptor and the process data in the Q9 layout,
 * fill in the identity fields and enter the process in the Q9
 * process table.
 *
 * Parameters:
 *   p - freshly allocated process (id, parent, priority, state set)
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_MEMFUL.
 */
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
    Q9X_PbPut32(p->os_data, Q9X_PDA_MAIN_ID, p->id);
    Q9X_PbPut32(p->os_data, Q9X_PDA_USER, 0U);      /* superuser */
    /* Current and alternate module directory: those of the parent (the
     * root without one), each counted as used. */
    {
        const Q9X_Process *parent = Q9X_ProcLookup(&Q9X_g.procs, p->parent_id);
        uint8_t *exec_dir = Q9X_MdNodeRoot();
        uint8_t *data_dir = Q9X_MdNodeRoot();

        if (parent != NULL && parent != p && parent->os_data != NULL) {
            exec_dir = (uint8_t *)Q9X_PbGet32(parent->os_data, Q9X_PDA_EXEC_DIR);
            data_dir = (uint8_t *)Q9X_PbGet32(parent->os_data, Q9X_PDA_DATA_DIR);
        }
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

/*
 * free_descriptor
 * Release the descriptor of a process for good: Q9 view, process
 * table entry and the slot in our own table.
 *
 * Parameters:
 *   p - process that is off all queues
 * Returns:
 *   Nothing.
 */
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

/*
 * io_fork / io_exit
 * Tell the I/O manager about a new or an ending process (Q$Iofork,
 * Q$Ioexit, called from system state).
 * Without an I/O manager the result is QErr$UnkSvc.
 *
 * Parameters:
 *   parent_id, child_id - processes for Q$Iofork
 *   paths               - number of paths the child inherits
 *   process_id          - ending process for Q$Ioexit
 * Returns:
 *   Error code of the I/O manager.
 */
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

/*
 * create_process
 * Common part of process creation: allocate data+stack memory, the
 * kernel stack (user state only) and a descriptor.
 *
 * Parameters:
 *   memory_size - bytes for static data plus stack
 *   user_state  - non-zero: ring 3 process
 *   priority    - process priority
 *   parent_id   - creating process, 0 = kernel
 *   name        - diagnostic name
 *   process     - receives the descriptor
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_MEMFUL or Q9_ERR_PRCFUL.
 */
static uint32_t create_process(size_t memory_size, int user_state,
                               uint16_t priority, uint16_t parent_id,
                               const char *name, Q9X_Process **process)
{
    Q9X_Process *p = NULL;
    void *memory = NULL;
    void *kstack = NULL;
    size_t kstack_size = KSTACK_SIZE;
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

/*
 * Q9X_TaskInit
 * Turn the boot context into the system process (ID 1): it owns the boot
 * stack, is never queued and runs whenever nothing else is active.
 *
 * Parameters:
 *   None.
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_PRCFUL or Q9_ERR_MEMFUL.
 */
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

/* Parameter checks shared by fork and chain: only program modules in
 * object code run. */
static uint32_t check_program(const Q9X_ModDirEntry *entry,
                              const uint8_t *params, uint32_t param_size)
{
    if (param_size > FORK_PARAM_LIMIT || (param_size != 0U && params == NULL))
        return Q9_ERR_PARAM;
    if (entry->info.type != Q9X_MT_PROGRAM || entry->info.language != 1U)
        return Q9_ERR_NEMOD;
    return Q9_ERR_OK;
}

/*
 * image_size
 * Size of a process memory block: static data, stack (module stack +
 * extra memory), parameter copy and fork record.
 *
 * Parameters:
 *   entry        - program module
 *   param_area   - parameter size rounded to 4
 *   extra_memory - extra stack requested by the creator
 *   total        - receives the size
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_MEMFUL (overflow).
 */
static uint32_t image_size(const Q9X_ModDirEntry *entry, uint32_t param_area,
                           uint32_t extra_memory, uint32_t *total)
{
    uint32_t stack_size = entry->info.stack_size < Q9X_CFG_MIN_STACK
        ? Q9X_CFG_MIN_STACK : entry->info.stack_size;

    if (extra_memory > UINT32_MAX - stack_size - param_area - Q9X_FP_SIZE)
        return Q9_ERR_MEMFUL;
    stack_size += extra_memory + param_area + Q9X_FP_SIZE;
    if (stack_size > UINT32_MAX - entry->info.data_size - Q9X_ARENA_GRANULE)
        return Q9_ERR_MEMFUL;
    *total = entry->info.data_size + stack_size;
    return Q9_ERR_OK;
}

/* Build the static data area of a module at the bottom of a block. */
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

/* Where the parameter copy lies: below the fork record at the top. */
static uint8_t *param_top(const Q9X_Process *process, uint32_t param_area)
{
    return (uint8_t *)process->memory + process->memory_size
        - Q9X_FP_SIZE - param_area;
}

/*
 * start_image
 * Memory image and entry state as in the Q9 interface:
 *   memory block = static data | stack | copy of the parameters |
 *                  fork parameter record (Q9X_FP_*, 32 bytes)
 *   EAX = address of the fork parameter record
 *   EBX = static data base + data bias of the module header
 *   ESP = address of the parameter copy (stack grows down from there)
 * The parameters must already be copied (param_top).
 *
 * Parameters:
 *   process     - process with its memory block
 *   entry       - program module
 *   priority    - priority recorded for the program
 *   param_area  - parameter size rounded to 4
 *   param_size  - parameter size
 *   path_count  - number of inherited paths
 * Returns:
 *   The fork parameter record.
 */
static uint8_t *start_image(Q9X_Process *process, const Q9X_ModDirEntry *entry,
                            uint16_t priority, uint32_t param_area,
                            uint32_t param_size, uint16_t path_count)
{
    uint8_t *top = (uint8_t *)process->memory + process->memory_size;
    uint8_t *record = top - Q9X_FP_SIZE;
    uint8_t *param_copy = param_top(process, param_area);

    Q9X_PbPut32(record, Q9X_FP_PROCID, process->id);
    Q9X_PbPut32(record, Q9X_FP_OWNER, 0U);          /* group.user: superuser */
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

/*
 * Q9X_TaskFork
 * Create a process from a module: link it, allocate data + stack, build
 * the static data area (initialized data, relocation) and activate it.
 * Modules with the supervisor-state attribute run in ring 0, all others
 * in ring 3.
 *
 * Memory image and entry state follow the Q9 interface:
 *   memory block = static data | stack | copy of the parameters |
 *                  fork parameter record (Q9X_FP_*, 32 bytes)
 *   EAX = address of the fork parameter record
 *   EBX = static data base + data bias of the module header
 *   ESP = address of the parameter copy (stack grows down from there)
 *   no return address: the process ends itself with Q$Exit
 *
 * Parameters:
 *   name         - module name
 *   type         - required module type, Q9X_MT_ANY = any
 *   priority     - process priority
 *   params       - parameter area to copy, may be NULL when size is 0
 *   param_size   - size of the parameter area in bytes
 *   extra_memory - bytes added to the stack area of the module
 *   path_count   - number of inherited I/O paths (recorded only)
 *   parent_id    - creating process, 0 = kernel or orphan
 *   process_id   - optional: receives the new process ID
 * Returns:
 *   Q9_ERR_OK or the error of the failing step.
 */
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

/*
 * Q9X_TaskForkModule
 * Create a process from a module the caller has already linked (Q$Forkm
 * and the second half of Q$Fork). The link belongs to the new process;
 * on failure it is dropped.
 *
 * Parameters:
 *   entry - linked directory entry
 *   others as Q9X_TaskFork
 * Returns:
 *   Q9_ERR_OK or the error of the failing step.
 */
uint32_t Q9X_TaskForkModule(Q9X_ModDirEntry *entry, uint16_t priority,
                            const uint8_t *params, uint32_t param_size,
                            uint32_t extra_memory, uint16_t path_count,
                            uint16_t parent_id, uint16_t *process_id)
{
    Q9X_Process *process = NULL;
    uint8_t *record;
    uint32_t param_area = (param_size + 3U) & ~3U;
    uint32_t total;
    uint32_t error;

    error = check_program(entry, params, param_size);
    if (error == Q9_ERR_OK)
        error = image_size(entry, param_area, extra_memory, &total);
    if (error != Q9_ERR_OK) {
        (void)Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
        return error;
    }
    error = create_process(total,
                           (entry->info.attributes & MOD_ATTR_SUPSTAT) == 0U,
                           priority, parent_id, Q9X_ModDirName(entry),
                           &process);
    if (error != Q9_ERR_OK) {
        (void)Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
        return error;
    }
    process->module_entry = entry;
    if (prepare_statics(entry, process->memory) != Q9_ERR_OK) {
        /* Not started yet: release it right away, nobody waits for it. */
        process->parent_id = 0U;
        process->state = Q9X_PROC_DEAD;
        Q9X_g.reap_pending = process;
        Q9X_TaskReap();
        return Q9_ERR_BMID;
    }
    if (param_size != 0U)
        memcpy(param_top(process, param_area), params, param_size);
    record = start_image(process, entry, priority, param_area, param_size,
                         path_count);

    /* The I/O manager gives the child its I/O data and inherited paths;
     * without one (QErr$UnkSvc) the child simply has no paths. The creator is the parent from the I/O point of view. */
    error = io_fork(Q9X_g.sched.current->id, process->id, path_count);
    if (error == Q9_ERR_UNKSVC) {
        Q9X_PbPut16(record, Q9X_FP_PATHS, 0U);
    } else if (error != Q9_ERR_OK) {
        process->parent_id = 0U;
        process->state = Q9X_PROC_DEAD;
        Q9X_g.reap_pending = process;
        Q9X_TaskReap();
        return error;
    }

    if (process_id != NULL)
        *process_id = process->id;
    if (!Q9X_DebugForkHook(process))    /* Q$Dfork: waits for its debugger */
        Q9X_SchedActivate(&Q9X_g.sched, process);
    os_sync(process);
    return Q9_ERR_OK;
}

/*
 * Q9X_TaskChain
 * Q$Chain: the running process continues with another program: same
 * process ID, parent, children and I/O paths, a new memory block with
 * the new module's static data, stack and parameters. The new image is
 * built first, so a failure leaves the caller running; then the old
 * memory, module, libraries and alarms are released and the caller's
 * register frame is replaced. Only a user-state process calling from its
 * own code can chain, and only to a user-state program.
 *
 * Parameters:
 *   entry        - linked program module (the link passes to the process)
 *   priority     - new priority, 0 = keep
 *   params, param_size, extra_memory, path_count - as for Q$Fork
 *   frame        - register frame of the caller's service call
 * Returns:
 *   Q9_ERR_OK (the frame now starts the new program) or an error; on an
 *   error the link of entry is dropped.
 */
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
     * 0xB0001. */
    if (error == Q9_ERR_OK && Q9X_TaskOwner(p)->threads > 1U)
        error = Q9_ERR_TSTATE;
    if (error == Q9_ERR_OK &&
        (!p->user_state || (entry->info.attributes & MOD_ATTR_SUPSTAT) != 0U ||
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
    for (i = 0U; i < Q9X_PROC_MEMBLOCKS; ++i) {
        if (p->blocks[i].address != NULL)
            (void)Q9X_ArenaFree(&Q9X_g.arena, p->blocks[i].address,
                                p->blocks[i].size);
        p->blocks[i].address = NULL;
    }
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
    p->signal_count = 0U;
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

/*
 * Q9X_TaskCreateKernel
 * Create a system-state process running a kernel function (cdecl call
 * layout: argument and the exit stub as return address on the stack);
 * the function's return value becomes the exit status.
 *
 * Parameters:
 *   entry      - function to run
 *   argument   - its argument
 *   priority   - process priority
 *   stack_size - stack size in bytes
 *   name       - diagnostic name
 *   process_id - optional: receives the new process ID
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_MEMFUL or Q9_ERR_PRCFUL.
 */
uint32_t Q9X_TaskCreateKernel(Q9X_TaskEntry entry, void *argument,
                              uint16_t priority, uint32_t stack_size,
                              const char *name, uint16_t *process_id)
{
    Q9X_Process *process = NULL;
    uint32_t *sp;
    uint32_t error;

    if (stack_size < Q9X_CFG_MIN_STACK)
        stack_size = Q9X_CFG_MIN_STACK;
    error = create_process(stack_size, 0, priority, 0U, name, &process);
    if (error != Q9_ERR_OK)
        return error;
    sp = (uint32_t *)((uint8_t *)process->memory + process->memory_size);
    *--sp = (uint32_t)argument;
    *--sp = (uint32_t)Q9X_TaskExitStub;
    build_frame(process, (uint32_t)entry, 0U, 0U, (uint32_t)sp);
    if (process_id != NULL)
        *process_id = process->id;
    Q9X_SchedActivate(&Q9X_g.sched, process);
    return Q9_ERR_OK;
}

/*
 * finish_sleep
 * A process that slept with Q$Sleep runs again: write the ticks that were
 * left (0 when the time was up or there was no limit) and the signal that
 * ended the sleep (0 for the wake-up signal and Q$Aproc) into its block.
 *
 * Parameters:
 *   p - process about to resume
 * Returns:
 *   Nothing.
 */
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

/*
 * Q9X_TaskSwitch
 * Store the interrupted context in the current process and resume the
 * process the scheduler selects. A process that just died is queued for
 * cleanup; it is reaped later, once the CPU has left its stack. The
 * interrupt nesting depth travels with the process: a process that
 * blocked in system state resumes inside its nested dispatch.
 *
 * Parameters:
 *   frame - trap frame of the current process
 * Returns:
 *   Trap frame of the process to run next.
 */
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

/*
 * Q9X_TaskExitCurrent
 * Terminate the running process: the I/O manager closes its paths while
 * the process is still current, then the switch happens on return from
 * the current interrupt.
 *
 * Parameters:
 *   status - exit status
 * Returns:
 *   Nothing.
 */
static int end_group(Q9X_Process *main, uint32_t status);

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

/*
 * raise_exception
 * Hand an exception of a user-state process to the routine it set with
 * Q$Strap: below the exception stack (or the
 * current stack when none was given) go the old EAX, the old ESP, the
 * error code and the old EIP; the routine then starts with EAX = the
 * exception number and ESP pointing one word below that record.
 *
 * Parameters:
 *   current - faulting process (user state)
 *   frame   - its register frame
 * Returns:
 *   Non-zero when the routine takes the exception.
 */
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
    if (stack < 0x14U)
        return 0;
    top = (uint8_t *)stack;
    Q9X_PbPut32(top - 4, 0U, frame->eax);
    Q9X_PbPut32(top - 8, 0U, frame->user_esp);
    Q9X_PbPut32(top - 12, 0U, Q9X_TrapErrorCode);
    Q9X_PbPut32(top - 16, 0U, frame->eip);
    frame->eax = vector;
    frame->user_esp = stack - 0x14U;
    frame->eip = routine;
    return 1;
}

/*
 * Q9X_TaskFault
 * Default treatment of an exception or unexpected software interrupt:
 * a user-state process with an exception routine (Q$Strap) continues
 * there, any other faulting process is terminated; a fault of the kernel
 * itself (system process, before the scheduler runs, or ring 0 code of a
 * user-state process) is fatal.
 *
 * Parameters:
 *   frame - trap frame of the faulting context
 * Returns:
 *   Nothing (does not return on a kernel fault).
 */
void Q9X_TaskFault(Q9X_TrapFrame *frame)
{
    Q9X_Process *current = Q9X_g.sched.current;

    if (current == NULL || current == Q9X_g.sched.idle ||
        (current->user_state && (frame->cs & 3U) == 0U))
        Q9X_Panic("unhandled trap in kernel context", frame);
    if (current->user_state && raise_exception(current, frame))
        return;
    if (Q9X_DebugFault(current, frame, 0x100U + frame->vector))
        return;                         /* a debugged child stops instead */
    Q9X_KPrintf("Q9X: process %u (%s) killed by trap %u at %08x\n",
                current->id, current->name, frame->vector, frame->eip);
    Q9X_TaskExitCurrent(0x100U + frame->vector);
}

/* ---- exit status and Q$Wait ----------------------------------------------- */

/* Hand a terminated child to its waiting parent and free the descriptor. */
static void finish_wait(uint8_t *block, Q9X_Process *child)
{
    Q9X_PbPut32(block, Q9X_WAIT_CHILD, child->id);
    Q9X_PbPut32(block, Q9X_WAIT_STATUS, child->exit_status);
    free_descriptor(child);
}

/*
 * Q9X_TaskReap
 * Free memory, kernel stack and module link of the pending dead process
 * (must not run on that process's own stack). Its children become
 * orphans. The descriptor is kept as a zombie while a parent may still
 * ask for the exit status; a parent already in Q$Wait is woken.
 *
 * Parameters:
 *   None.
 * Returns:
 *   Nothing.
 */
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
    for (i = 0U; i < Q9X_PROC_MEMBLOCKS; ++i) {
        /* System memory the process requested and never returned. */
        if (dead->blocks[i].address != NULL)
            (void)Q9X_ArenaFree(&Q9X_g.arena, dead->blocks[i].address,
                                dead->blocks[i].size);
        dead->blocks[i].address = NULL;
    }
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

    /* Step 2: orphan the children; nobody will wait for their zombies. */
    for (i = 0U; i < Q9X_g.procs.capacity; ++i) {
        Q9X_Process *child = &Q9X_g.procs.slots[i];

        if (child->state == Q9X_PROC_FREE || child->parent_id != dead->id)
            continue;
        child->parent_id = 0U;
        if (child->os_desc != NULL)
            Q9X_PbPut32(child->os_desc, Q9X_OD_PARENT, 0U);
        if (child->state == Q9X_PROC_ZOMBIE)
            free_descriptor(child);
    }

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

/*
 * Q9X_TaskWait
 * Q$Wait: return ID and exit status of a terminated child. Without a
 * terminated child the caller is suspended until one ends (or a signal
 * arrives, then the child ID is 0). With a child ID only that child
 * counts (service 93); a signal then ends the wait with 0xB1 and the
 * signal number in the block.
 *
 * Parameters:
 *   block - caller's parameter block (results in ARG0/ARG1)
 *   child - ID of the child to wait for, 0 = any
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_NOCHLD (no child at all) or Q9_ERR_IPRCID (the given
 *   process is not a child of the caller).
 */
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

/* End a Q$Wait (or a wait for one child) without a child: ID 0; for a
 * wait for one child the result 0xB1 and the signal.
 * The process is not activated here. */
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

/* End the wait and put the process into the active queue. */
static void abort_wait(Q9X_Process *target, uint32_t signal)
{
    end_wait(target, signal);
    Q9X_SchedActivate(&Q9X_g.sched, target);
}

/*
 * Q9X_TaskActivate
 * Put a process into the active queue whatever it waits for (Q$Aproc
 * and the wake-up signal): an
 * event wait ends without error, a semaphore wait with 0xB1 (the result
 * the P operation sets before it sleeps), a Q$Wait with child ID 0, a
 * sleep early; a suspended process continues. A running or already
 * active process is left alone.
 *
 * Parameters:
 *   target - process
 * Returns:
 *   Nothing.
 */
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

/*
 * Q9X_TaskSuspend
 * Q$Sspd: take a process out of every queue until Q$Aproc or a signal
 * activates it again. A wait it was in ends (event
 * wait without error, semaphore wait with 0xB1, Q$Wait with child ID 0);
 * the caller suspends itself with its own ID or 0.
 *
 * Parameters:
 *   target - process to suspend
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_IPRCID (system process, not alive).
 */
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

/*
 * enter_intercept
 * Redirect a process to its intercept routine: keep a copy of the
 * interrupted frame, then let the frame resume at the routine with
 * EAX = signal code and EBX = intercept data.
 *
 * Parameters:
 *   process - receiver with an intercept routine
 *   frame   - trap frame the process will resume from
 *   signal  - signal code
 * Returns:
 *   Nothing.
 */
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

/*
 * kill_process
 * Terminate a process from outside (kill signal or signal without
 * intercept routine).
 *
 * Parameters:
 *   target - process to end
 *   status - its exit status
 * Returns:
 *   Nothing.
 */
static void thread_end(Q9X_Process *thread, uint32_t status);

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

/*
 * interrupt_block
 * End the sleep, event wait or Q$Wait of a receiver of a signal so that
 * it can react to it (Q$Wait reports child ID 0, an event wait fails
 * with the signal).
 *
 * Parameters:
 *   target - receiver of the signal
 *   signal - the signal (0 for a kill)
 * Returns:
 *   Nothing.
 */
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

/*
 * Q9X_TaskSignalSlots
 * Size of the signal queue of a process: set with Q$Sigrs, otherwise the
 * value of the init module (the default), otherwise
 * Q9X_SIG_QUEUE.
 *
 * Parameters:
 *   p - process
 * Returns:
 *   Number of signals the queue holds.
 */
uint32_t Q9X_TaskSignalSlots(const Q9X_Process *p)
{
    uint32_t slots = p->sig_slots;

    if (slots == 0U)
        slots = Q9X_g.init.max_signals;
    if (slots == 0U)
        slots = Q9X_SIG_QUEUE;
    return slots > Q9X_SIG_QUEUE_MAX ? Q9X_SIG_QUEUE_MAX : slots;
}

/* Queue a signal for later delivery; Q9_ERR_USIGP when the queue is full.
 * One slot stays reserved for the signals below 32. */
static uint32_t queue_signal(Q9X_Process *target, uint32_t signal)
{
    uint32_t limit = Q9X_TaskSignalSlots(target);

    if (signal > 0x1FU)
        --limit;
    if (target->signal_count >= limit)
        return Q9_ERR_USIGP;
    target->signals[target->signal_count++] = signal;
    return Q9_ERR_OK;
}

/*
 * Q9X_TaskSignalResize
 * Q$Sigrs: change the size of the caller's signal queue. 0 is refused, and so is a smaller queue while signals are
 * pending; more than Q9X_SIG_QUEUE_MAX gives "no RAM".
 *
 * Parameters:
 *   signals - new size
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_PARAM or Q9_ERR_NORAM.
 */
uint32_t Q9X_TaskSignalResize(uint32_t signals)
{
    Q9X_Process *current = Q9X_g.sched.current;

    if (signals == 0U ||
        (signals < Q9X_TaskSignalSlots(current) && current->signal_count != 0U))
        return Q9_ERR_PARAM;
    if (signals > Q9X_SIG_QUEUE_MAX)
        return Q9_ERR_NORAM;
    current->sig_slots = (uint16_t)signals;
    return Q9_ERR_OK;
}

/*
 * Q9X_TaskClearSignals
 * Q$Clrsigs: drop the pending signals of a process (and a pending
 * wake-up mark).
 *
 * Parameters:
 *   process_id - process
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_IPRCID.
 */
uint32_t Q9X_TaskClearSignals(uint32_t process_id)
{
    Q9X_Process *target = process_id == 0U || process_id > 0xFFFFU
        ? NULL : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)process_id);

    if (target == NULL || target->state == Q9X_PROC_FREE)
        return Q9_ERR_IPRCID;
    target->signal_count = 0U;
    target->wake_pending = 0U;
    return Q9_ERR_OK;
}

/* Take the oldest queued signal. */
static uint32_t dequeue_signal(Q9X_Process *process)
{
    uint32_t signal = process->signals[0];
    uint8_t i;

    --process->signal_count;
    for (i = 0U; i < process->signal_count; ++i)
        process->signals[i] = process->signals[i + 1U];
    return signal;
}

/*
 * in_system_state
 * Tell whether a signal receiver is executing a service (system state):
 * then its saved frame is not its own code and the signal must wait
 * until the service is done.
 *
 * Parameters:
 *   target - receiver
 *   frame  - trap frame of the caller of Q$Send
 * Returns:
 *   Non-zero when the receiver is in system state.
 */
static int in_system_state(const Q9X_Process *target,
                           const Q9X_TrapFrame *frame)
{
    if (target == Q9X_g.sched.current)
        return frame == NULL || frame->vector == Q9X_FRAME_SYNTHETIC ||
               Q9X_g.isr_depth > 1U;
    return target->isr_depth > 1U;
}

/*
 * Q9X_TaskSend
 * Q$Send. QSig$Wake only ends a sleep. QSig$Kill, and any signal sent to a
 * process without intercept routine, terminates the receiver. Otherwise
 * the intercept routine is entered (or the signal is queued while the
 * routine is still running) and a sleeping or waiting receiver is
 * activated. A receiver in system state (blocked inside a service) is
 * not touched: the kill or the signal is kept pending, its sleep or wait
 * ends, and the kernel acts once it returns to its own code.
 *
 * Parameters:
 *   process_id - receiver
 *   signal     - signal code
 *   frame      - trap frame of the caller (needed for a signal to self)
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_IPRCID or Q9_ERR_USIGP.
 */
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

/*
 * Q9X_TaskUserReturn
 * Called by the dispatcher when the current process is about to resume
 * its own code (outermost dispatch level), still on its own stack: a
 * kill that arrived while it was in system state ends it now; a queued
 * signal enters the intercept routine (or ends the process when the
 * routine has been removed meanwhile).
 *
 * Parameters:
 *   frame - frame the current process resumes
 * Returns:
 *   Nothing.
 */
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
    if (current->signal_count != 0U && !current->icpt_active &&
        current->sig_mask == 0U) {
        uint32_t signal = dequeue_signal(current);

        if (current->icpt_handler == 0U)
            Q9X_TaskExitCurrent(signal);
        else
            enter_intercept(current, frame, signal);
    }
}

/*
 * Q9X_TaskIntercept
 * Q$Icpt: set (or with handler 0 remove) the intercept routine.
 *
 * Parameters:
 *   handler - address of the routine
 *   data    - value passed to it in EBX
 * Returns:
 *   Q9_ERR_OK.
 */
uint32_t Q9X_TaskIntercept(uint32_t handler, uint32_t data)
{
    Q9X_Process *current = Q9X_g.sched.current;

    current->icpt_handler = handler;
    current->icpt_data = data;
    return Q9_ERR_OK;
}

/*
 * Q9X_TaskReturnFromIntercept
 * Q$RTE: restore the context that was interrupted by the signal and
 * resume it; a queued signal re-enters the routine first. The restored
 * frame may overlap the caller's parameter block, so no status is
 * written back.
 *
 * Parameters:
 *   None.
 * Returns:
 *   Q9X_SVC_NO_STATUS, or Q9_ERR_PARAM outside an intercept routine.
 */
uint32_t Q9X_TaskReturnFromIntercept(void)
{
    Q9X_Process *current = Q9X_g.sched.current;
    Q9X_TrapFrame *frame = (Q9X_TrapFrame *)current->icpt_frame;

    if (!current->icpt_active)
        return Q9_ERR_PARAM;
    memcpy(frame, current->icpt_saved, frame_size(current));
    current->icpt_active = 0U;

    if (current->signal_count != 0U && current->icpt_handler != 0U &&
        current->sig_mask == 0U)
        enter_intercept(current, frame, dequeue_signal(current));
    Q9X_g.frame_override = frame;       /* resume this frame, not the INT */
    return Q9X_SVC_NO_STATUS;
}

/*
 * Q9X_TaskSignalMask
 * Q$Sigmask: 0 clears the mask level, 1 raises it, -1 lowers it (not
 * below 0). While the level is above 0 signals are
 * queued; queued ones are delivered once it is 0 again and the process
 * returns to its own code. The level is also kept in the descriptor.
 *
 * Parameters:
 *   mode - 0, 1 or 0xFFFFFFFF
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_PARAM.
 */
uint32_t Q9X_TaskSignalMask(uint32_t mode)
{
    Q9X_Process *current = Q9X_g.sched.current;

    if (mode == 0U)
        current->sig_mask = 0U;
    else if (mode == 1U && current->sig_mask != 0xFFFFU)
        ++current->sig_mask;
    else if (mode == 0xFFFFFFFFU && current->sig_mask != 0U)
        --current->sig_mask;
    else if (mode != 1U && mode != 0xFFFFFFFFU)
        return Q9_ERR_PARAM;
    if (current->os_desc != NULL)
        Q9X_PbPut16(current->os_desc, Q9X_OD_SIG_MASK, current->sig_mask);
    return Q9_ERR_OK;
}

/* ---- end notification, allocated descriptors -------------------------------- */

/*
 * Q9X_TaskChildNotify
 * Service 93 operation 1: send the caller the given signal when the
 * child ends (at once when it has ended already); only one process may
 * ask per child (QErr$Permit otherwise). Operation 2 withdraws the request
 * of the caller (QErr$Permit when it is not the caller's).
 *
 * Parameters:
 *   child_id  - child of the caller (of its process for a thread)
 *   operation - 1 or 2
 *   signal    - signal for operation 1
 *   frame     - register frame of the caller
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_IPRCID (no such child), Q9_ERR_PERMIT or the error
 *   of sending the signal.
 */
uint32_t Q9X_TaskChildNotify(uint32_t child_id, uint32_t operation,
                             uint32_t signal, Q9X_TrapFrame *frame)
{
    Q9X_Process *current = Q9X_g.sched.current;
    Q9X_Process *child;

    child = child_id == 0U || child_id > 0xFFFFU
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

/*
 * Q9X_TaskAllocDesc
 * Q$Allprc: allocate a process descriptor with process data and an
 * entry in the process table; it never runs (state ALLOCATED) until
 * Q$Retpd returns it.
 *
 * Parameters:
 *   process_id - receives the ID
 *   descriptor - receives the descriptor in the Q9 layout
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_PRCFUL or Q9_ERR_MEMFUL.
 */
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

/*
 * Q9X_TaskReturnDesc
 * Q$Retpd: release a descriptor allocated with Q$Allprc.
 * [PROVISIONAL] Only descriptors allocated this way are accepted.
 *
 * Parameters:
 *   process_id - ID from Q$Allprc
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_IPRCID.
 */
uint32_t Q9X_TaskReturnDesc(uint32_t process_id)
{
    Q9X_Process *p = process_id > 0xFFFFU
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

/* See q9x86_task.h. */
Q9X_Process *Q9X_TaskOwner(Q9X_Process *process)
{
    Q9X_Process *main;

    if (process == NULL || process->thread_of == 0U)
        return process;
    main = Q9X_ProcLookup(&Q9X_g.procs, process->thread_of);
    return main != NULL ? main : process;
}

/* A thread stops using the shared process data (before the main
 * process releases it). */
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

/*
 * drop_thread
 * Release a thread that does not run: off all queues, its kernel stack,
 * its own stack and its descriptor.
 *
 * Parameters:
 *   thread - thread descriptor (not the current process)
 * Returns:
 *   Nothing.
 */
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

/*
 * end_group
 * The process of main ends: release all its other threads. When the
 * caller is one of these threads, it also ends the main process (and
 * itself) here.
 *
 * Parameters:
 *   main   - main process with threads
 *   status - exit status of the process
 * Returns:
 *   1 when the main process was ended here, 0 when the caller still has
 *   to end it the usual way.
 */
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

/*
 * thread_end
 * End one thread (thread exit or a kill signal for it). The main
 * thread keeps the process resources while others run. With the last
 * thread the process ends with status 0.
 *
 * Parameters:
 *   thread - ending thread (or main process with threads)
 *   status - its exit status
 * Returns:
 *   Nothing.
 */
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

/*
 * Q9X_TaskThreadCreate
 * Service 25: start a thread of the calling process at the given entry
 * with EAX = argument, EBX = the process's static data (with the module's
 * bias) and ESP = the given stack top. From block edition 2 on a stack
 * size makes the kernel allocate the stack (top and usable size are
 * reported back). The thread gets the caller's priority unless one is
 * given, and the word at the given address is exchanged for it at every
 * switch.
 *
 * Parameters:
 *   block   - parameter block (Q9X_THC_*)
 *   edition - edition of the block
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_IPRCID (system process), Q9_ERR_PARAM (no stack),
 *   Q9_ERR_PRCFUL or Q9_ERR_MEMFUL.
 */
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
    size_t kstack_size = KSTACK_SIZE;
    uint32_t statics;
    uint32_t error = Q9_ERR_OK;

    if (caller == Q9X_g.sched.idle || main->os_data == NULL ||
        main->module_entry == NULL)
        return Q9_ERR_IPRCID;
    if (main->threads >= Q9X_THREAD_MAX)
        return Q9_ERR_PRCFUL;
    Q9X_TaskReap();
    if (edition >= 2U && Q9X_PbGet32(block, Q9X_THC_STKSIZE) != 0U) {
        stack_size = Q9X_PbGet32(block, Q9X_THC_STKSIZE);
        error = Q9X_ArenaAlloc(&Q9X_g.arena, &stack_size, &stack);
        if (error != Q9_ERR_OK)
            return error;
        top = ((uint32_t)stack + (uint32_t)stack_size) & ~3U;
        Q9X_PbPut32(block, Q9X_THC_STACK, top);
        Q9X_PbPut32(block, Q9X_THC_STKSIZE, top - (uint32_t)stack);
    }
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
    Q9X_MdNodeUseDir((uint8_t *)Q9X_PbGet32(main->os_data, Q9X_PDA_EXEC_DIR), 1);
    Q9X_MdNodeUseDir((uint8_t *)Q9X_PbGet32(main->os_data, Q9X_PDA_DATA_DIR), 1);
    proc_table_set(thread->id, thread->os_desc);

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

/*
 * Q9X_TaskThreadExit
 * Service 30: end the calling thread. Only a process that has created
 * threads (or one of its threads) may call it (QErr$Permit otherwise).
 *
 * Parameters:
 *   status - exit status of the thread
 * Returns:
 *   Q9_ERR_OK (the caller does not run again) or Q9_ERR_PERMIT.
 */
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

/*
 * Q9X_TaskThreadControl
 * Service 42: operation 1 detaches a thread (a second time 0xB0001),
 * operation 2 names the word exchanged for a thread at every switch
 * (0 = none). The thread must belong to the caller's process.
 *
 * Parameters:
 *   operation - 1 or 2
 *   thread_id - thread (or main process) ID
 *   pointer   - operation 2: address of the word
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_PERMIT (no threads), Q9_ERR_IPRCID, Q9_ERR_TSTATE or
 *   Q9_ERR_UNKSVC (other operation).
 */
uint32_t Q9X_TaskThreadControl(uint32_t operation, uint32_t thread_id,
                               uint32_t pointer)
{
    Q9X_Process *main = Q9X_TaskOwner(Q9X_g.sched.current);
    Q9X_Process *target;

    if (main->threads == 0U)
        return Q9_ERR_PERMIT;
    if (operation != 1U && operation != 2U)
        return Q9_ERR_UNKSVC;
    target = thread_id > 0xFFFFU ? NULL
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

/* ---- helpers for the debugger interface (q9x86_debug.c) ------------------ */

/* See q9x86_task.h. A user-state process enters the kernel from its own
 * code always at the top of its kernel stack, so its frame lies there. */
Q9X_TrapFrame *Q9X_TaskUserFrame(Q9X_Process *p)
{
    if (!p->user_state || p->kstack == NULL)
        return (Q9X_TrapFrame *)p->saved_frame;
    return (Q9X_TrapFrame *)((uint8_t *)p->kstack + p->kstack_size
                             - sizeof(Q9X_TrapFrame));
}

/* See q9x86_task.h. */
void Q9X_TaskKill(Q9X_Process *target, uint32_t status)
{
    kill_process(target, status);
}

/* See q9x86_task.h. */
void Q9X_TaskCollect(Q9X_Process *child, uint16_t parent_id)
{
    if (child->state == Q9X_PROC_ZOMBIE && child->parent_id == parent_id)
        free_descriptor(child);
}

/* See q9x86_task.h. */
uint32_t Q9X_TaskQueueSignal(Q9X_Process *target, uint32_t signal)
{
    return queue_signal(target, signal);
}

/* See q9x86_task.h. */
void Q9X_TaskInterrupt(Q9X_Process *target, uint32_t signal)
{
    interrupt_block(target, signal);
}

/* See q9x86_task.h. */
void Q9X_TaskSync(const Q9X_Process *p)
{
    os_sync(p);
}
