//-------------------------------------------------------------------------------------------------
// File:         q9x86_proc.h
//
// Description:  Process descriptor, process table and scheduler queues (portable part,
//               host-testable).
// Owner:        cla / afoe
// Version:      0.14
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Named constants instead of numbers                                       | cla
// 26-11-27| 0.12| sys_calls: services entered without INT (system state)                  | afoe
// 26-12-06| 0.13| Forward Q9X_QLink to kernel_common/q9k_sched.h                           | gud
// 26-12-07| 0.14| Forward Q9X_PROC_*, PID/owner constants and Q9X_MemBlock to q9k_proc.h   | gud
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_PROC_H
#define Q9X86_PROC_H

#include <stddef.h>
#include <stdint.h>

#include "../kernel_common/q9k_proc.h"
#include "../kernel_common/q9k_sched.h"

/* Process states. */
#define Q9X_PROC_FREE     Q9K_PROC_FREE     /* descriptor slot unused */
#define Q9X_PROC_ACTIVE   Q9K_PROC_ACTIVE   /* waiting in the active queue */
#define Q9X_PROC_RUNNING  Q9K_PROC_RUNNING  /* owns the CPU */
#define Q9X_PROC_SLEEPING Q9K_PROC_SLEEPING /* timed or indefinite sleep */
#define Q9X_PROC_DEAD     Q9K_PROC_DEAD     /* terminated, resources not yet released */
#define Q9X_PROC_WAITING  Q9K_PROC_WAITING  /* in Q$Wait until a child terminates */
#define Q9X_PROC_ZOMBIE   Q9K_PROC_ZOMBIE   /* released, status kept for the parent */

/* Signal codes (classic Q9 values). */
#define Q9X_SIG_KILL      0U   /* unconditional termination */
#define Q9X_SIG_WAKE      1U   /* wake a sleeping process, no intercept */
#define Q9X_SIG_ABORT     2U   /* keyboard abort */
#define Q9X_SIG_INTERRUPT 3U   /* keyboard interrupt */
#define Q9X_SIG_SYSTEM_LAST 0x1FU /* signals up to here are reserved for the system */
#define Q9X_PID_MAX         Q9K_PID_MAX         /* process and thread IDs are 16 bits */
#define Q9X_OWNER_USER_MASK Q9K_OWNER_USER_MASK /* owner group.user: user number in low half */
#define Q9X_EXIT_TRAP_BASE  Q9K_EXIT_TRAP_BASE  /* exit status of a process killed by trap n */

#define Q9X_SIG_QUEUE     4U   /* queue size without an init module value */
#define Q9X_SIG_QUEUE_MAX 256U /* largest queue Q$Sigrs can set */
#define Q9X_FRAME_WORDS   16U  /* 32-bit words of a full trap frame */
/* System memory blocks tracked per process; large programs own several
 * hundred blocks. */
#define Q9X_PROC_MEMBLOCKS 1024U
#define Q9X_PROC_LIBS     16U  /* subroutine library slots per process */
#define Q9X_PROC_TRAPS    16U  /* trap handler slots per process */
#define Q9X_PROC_USEMA    16U  /* usemaphore links kept per process */
#define Q9X_DBG_BREAKPOINTS 16U /* hard breakpoints per Q$Dexec */
#define Q9X_DBG_BLOCK     0x38U /* size of a Q$Dexec block */

/* One block of system memory owned by a process (Q$SRqMem). */
typedef Q9K_ProcMemBlock Q9X_MemBlock;

/* Circular doubly linked queue link; an unqueued link points to itself. */
typedef Q9K_QLink Q9X_QLink;

/* Process descriptor. The queue link must stay the first member. */
typedef struct Q9X_Process {
    Q9X_QLink link;             /* active or sleep queue membership */
    uint16_t id;                /* process ID (slot index + 1) */
    uint16_t parent_id;         /* creator, 0 = kernel or orphaned */
    uint16_t priority;          /* fixed priority assigned at creation */
    uint16_t age;               /* scheduling age inside the active queue */
    uint8_t state;              /* Q9X_PROC_* */
    uint8_t user_state;         /* non-zero: runs in ring 3 */
    uint8_t icpt_active;        /* non-zero: intercept routine is running */
    uint16_t signal_count;      /* number of queued signals */
    uint16_t sig_slots;         /* queue size (Q$Sigrs), 0 = system default */
    uint16_t sig_mask;          /* Q$Sigmask level, signals wait while > 0 */
    uint32_t sleep_delta;       /* ticks after the previous sleeper */
    uint32_t ticks;             /* CPU ticks consumed */
    uint32_t exit_status;       /* status passed to Q$Exit / fault code */
    void *saved_frame;          /* trap frame while not running */
    void *memory;               /* data + stack block from the arena */
    size_t memory_size;         /* size of that block */
    void *kstack;               /* ring 0 stack of a user-state process */
    size_t kstack_size;         /* size of that stack */
    void *module_entry;         /* module directory entry or NULL */
    const char *name;           /* name for diagnostics */
    uint8_t *wait_block;        /* Q$Wait parameter block while WAITING */
    uint32_t wait_for;          /* child waited for, 0 = any (service 93) */
    uint32_t usema_links[Q9X_PROC_USEMA]; /* IDs of linked usemaphores, 0 =
                                   free (dropped when the process ends) */
    uint32_t icpt_handler;      /* signal intercept routine, 0 = none */
    uint32_t icpt_data;         /* value passed to it in EBX */
    void *icpt_frame;           /* frame address interrupted by a signal */
    uint32_t icpt_saved[Q9X_FRAME_WORDS];   /* copy of that frame */
    uint32_t signals[Q9X_SIG_QUEUE_MAX];    /* queued signal codes */
    Q9X_MemBlock blocks[Q9X_PROC_MEMBLOCKS]; /* memory from Q$SRqMem */
    uint8_t *os_desc;           /* descriptor in the Q9 layout */
    uint8_t *os_data;           /* process data in the Q9 layout */
    uint32_t isr_depth;         /* interrupt nesting at the saved frame:
                                   1 = in its own code, >1 = system state */
    uint32_t sys_calls;         /* services entered through the service
                                   entry of the system globals (no INT)
                                   and not yet left: > 0 = system state */
    uint8_t kill_pending;       /* end the process on return to its code */
    uint32_t kill_status;       /* exit status for the pending kill */
    uint8_t *ev_record;         /* event the process waits for, or NULL */
    uint8_t *ev_block;          /* its Q$Event parameter block */
    struct Q9X_Process *wait_next; /* next waiter of the same event/lock */
    uint8_t *sema_block;        /* Q$Sema block while waiting, or NULL */
    uint8_t wake_pending;       /* wake-up signal arrived while not blocked */
    void *traps[Q9X_PROC_TRAPS]; /* trap handlers (Q$Tlink): module
                                   directory entries, NULL = free */
    size_t trap_sizes[Q9X_PROC_TRAPS]; /* memory allocated for each, 0 = none */
    void *libs[Q9X_PROC_LIBS];  /* subroutine libraries (Q$Slink): module
                                   directory entries, NULL = free */
    void *lib_mem[Q9X_PROC_LIBS]; /* their data areas, NULL = none */
    size_t lib_mem_size[Q9X_PROC_LIBS];
    uint16_t thread_of;         /* thread: ID of its main process, 0 = none */
    uint16_t threads;           /* main process: live threads including
                                   itself, 0 = never created one */
    uint8_t thread_flags;       /* Q9X_THREAD_* */
    uint32_t tls_ptr;           /* word exchanged at a switch, 0 = none */
    uint32_t tls_value;         /* this thread's value of that word */
    void *thread_stack;         /* stack allocated for the thread or NULL */
    size_t thread_stack_size;
    uint16_t notify_id;         /* process told when this one ends
                                   (service 93 operation 1), 0 = none */
    uint32_t notify_signal;     /* signal sent to it then */
    uint8_t *sleep_block;       /* Q$Sleep block while asleep, or NULL */
    uint32_t sleep_until;       /* tick count to wake at, 0 = no limit */
    uint32_t sleep_signal;      /* signal that arrived during the sleep */
    /* Debugging (q9x86_debug.c). */
    uint16_t debugger_id;       /* process debugging this one, 0 = none */
    uint16_t dexec_child;       /* debugger: child it waits for (Q$Dexec) */
    uint8_t debug_flags;        /* Q9X_DBG_F_* */
    uint8_t debug_mode;         /* mode of the running Q$Dexec */
    uint8_t debug_pending;      /* stop status + 1 at the next return to its
                                   own code, 0 = none */
    uint8_t bp_written;         /* hard breakpoints are in the code now */
    uint16_t bp_count;          /* hard breakpoints of the running Q$Dexec */
    uint32_t bp_addr[Q9X_DBG_BREAKPOINTS];
    uint8_t bp_save[Q9X_DBG_BREAKPOINTS]; /* code bytes under them */
    uint32_t debug_regs;        /* register buffer in the debugger's memory */
    uint32_t debug_fregs;       /* floating point register buffer */
    uint8_t *dexec_block;       /* Q$Dexec block of the waiting debugger */
    uint32_t debug_except;      /* exception/signal for the pending stop */
    uint32_t debug_exit;        /* exit status for the pending stop / Q$Dexit */
    uint8_t attach_block[Q9X_DBG_BLOCK]; /* debugger: block for Q$Dattach */
} Q9X_Process;

#define Q9X_PROC_DEBUG     Q9K_PROC_DEBUG /* debugged process waiting for its debugger
                                             (Q$Dexec), in no queue */
#define Q9X_DBG_F_FORKED   0x01U /* started with Q$Dfork (ends with the
                                    debugger), else attached */
#define Q9X_DBG_F_ENDED    0x02U /* called Q$Exit: only Q$Dexit is left */
#define Q9X_DBG_F_RUNNING  0x04U /* runs for a Q$Dexec */

#define Q9X_PROC_THREADEND Q9K_PROC_THREADEND /* main thread ended, other threads still run
                                                 (keeps the process resources) */
#define Q9X_PROC_ALLOCATED Q9K_PROC_ALLOCATED /* descriptor from Q$Allprc, never runs */
#define Q9X_PROC_SUSPENDED Q9K_PROC_SUSPENDED /* stopped by Q$Sspd, in no queue until
                                                 Q$Aproc or a signal activates it */
#define Q9X_THREAD_DETACHED 0x02U   /* nobody asks for its status */
#define Q9X_THREAD_ENDED    0x08U   /* thread exit was called */
#define Q9X_THREAD_MAX      128U    /* threads per process */

/* Process table over caller-provided descriptor storage. */
typedef struct {
    Q9X_Process *slots;
    uint16_t capacity;
    uint16_t in_use;
} Q9X_ProcTable;

/* Scheduler state: active queue (by age), sleep queue (delta list). */
typedef struct {
    Q9X_QLink active;           /* sentinel, highest age first */
    Q9X_QLink sleeping;         /* sentinel, earliest wake-up first */
    Q9X_Process *current;       /* running process */
    Q9X_Process *idle;          /* system process, runs when queue empty */
    uint32_t ticks;             /* ticks since scheduler start */
    uint16_t slice_ticks;       /* ticks per time slice */
    uint16_t slice_left;        /* ticks left in the current slice */
    uint16_t max_age;           /* aging limit, 0 = unlimited */
    uint16_t min_priority;      /* processes below it do not run, unless
                                   they are inside a service (system state) */
    uint8_t resched;            /* non-zero: switch at next opportunity */
} Q9X_Sched;

/* ---- process table (q9x86_proc.c) -------------------------------------- */

/* Bind a table to its storage and mark every slot free. */
void Q9X_ProcTableInit(Q9X_ProcTable *table, Q9X_Process *storage,
                       uint16_t capacity);

/* Allocate a zeroed descriptor with a fresh process ID. */
uint32_t Q9X_ProcAlloc(Q9X_ProcTable *table, Q9X_Process **process);

/* Translate a process ID into its descriptor (NULL when invalid). */
Q9X_Process *Q9X_ProcLookup(const Q9X_ProcTable *table, uint16_t id);

/* Release a descriptor. */
uint32_t Q9X_ProcFree(Q9X_ProcTable *table, Q9X_Process *process);

/* Record a system memory block as owned by a process. */
uint32_t Q9X_ProcMemAdd(Q9X_Process *process, void *address, size_t size);

/* Forget a recorded block; address and size must match exactly. */
uint32_t Q9X_ProcMemRemove(Q9X_Process *process, void *address, size_t size);

/* ---- scheduler (q9x86_sched.c) ------------------------------------------ */

/* Initialize the queues; idle becomes the running process. */
void Q9X_SchedInit(Q9X_Sched *sched, Q9X_Process *idle, uint16_t slice_ticks);

/* Put a process into the active queue (Q$AProc semantics with aging). */
void Q9X_SchedActivate(Q9X_Sched *sched, Q9X_Process *process);

/* Send a process to sleep for ticks (0 = until woken explicitly). */
void Q9X_SchedSleep(Q9X_Sched *sched, Q9X_Process *process, uint32_t ticks);

/* Wake a sleeping process early. */
uint32_t Q9X_SchedWake(Q9X_Sched *sched, Q9X_Process *process);

/* Take a process out of whatever queue it is in (state is not changed). */
void Q9X_SchedRemove(Q9X_Sched *sched, Q9X_Process *process);

/* Account one clock tick; returns non-zero when a switch is due. */
int Q9X_SchedTick(Q9X_Sched *sched);

/* Change the minimum priority a process needs to get the CPU. */
void Q9X_SchedSetMinPriority(Q9X_Sched *sched, uint16_t priority);

/* Choose the next process to run and make it current. */
Q9X_Process *Q9X_SchedSwitch(Q9X_Sched *sched);

#endif /* Q9X86_PROC_H */
