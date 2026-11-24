/*
 * File:        q9x86_debug.c
 * Description: Debugger interface as in Q9. A debugger starts a
 *              child under its control (Q$Dfork, Q$Dforkm) or takes over
 *              a running process (Q$Dattach). The child then waits in the
 *              state DEBUG (queue character 'd') until the debugger runs
 *              it with Q$Dexec: traced instruction by instruction (trap
 *              flag; modes SOFT and COUNT) or at full speed with INT3
 *              breakpoints in its code (mode HARD). The debugger sleeps
 *              meanwhile; it runs again when the child stops (instruction
 *              count used up, breakpoint, exception, signal, Q$Exit,
 *              Q$Fork, Q$Chain). The child's registers are exchanged
 *              through the debugger's register buffer, which has the
 *              layout of the register frame (0x40 bytes). Q$Dexit ends a
 *              forked child, or lets an attached process run on.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-24
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-24  fbl   Initial version.
 */

#include "q9x86_debug.h"
#include "q9x86_console.h"
#include "q9x86_errno.h"
#include "q9x86_module.h"
#include "q9x86_moddir.h"
#include "q9x86_osproc.h"
#include "q9x86_string.h"
#include "q9x86_svcnum.h"
#include "q9x86_sysglob.h"
#include "q9x86_task.h"

#define KERNEL_SERVICE_TAG 0x51395356U  /* same tag as in q9x86_svc.c */
#define EFLAGS_TF        0x00000100U    /* trap flag: single step */
#define BREAKPOINT_OPCODE 0xCCU         /* INT3 */
#define VEC_DEBUG        1U             /* single-step trap */
#define VEC_BREAKPOINT   3U             /* INT3 */
#define REGS_SIZE        0x40U          /* register buffer = register frame */
/* Flags the register buffer may change (CF, PF, AF, ZF, DF and OF are
 * taken from it, the others are kept). */
#define FLAGS_FROM_BUFFER 0x00000C55U
#define EXIT_SIGNALLED   0xB1U          /* exit status of a child stopped by
                                           a signal */
#define MOD_ATTR_SUPSTAT 0x20U          /* module attribute: system state */
#define IN_SERVICE_DEPTH 1U             /* deeper: inside a service */

/* Request of Q$Dfork for the fork it is about to do. */
static struct {
    const Q9X_Process *debugger;
    uint32_t regs;
    uint32_t fregs;
} fork_request;

/* Process with the given ID, or NULL. */
static Q9X_Process *process_of(uint32_t id)
{
    return id == 0U || id > 0xFFFFU
        ? NULL : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)id);
}

/* User number of a process (low half of group.user), 0 = superuser. */
static uint32_t user_of(const Q9X_Process *p)
{
    return p->os_data != NULL
        ? (Q9X_PbGet32(p->os_data, Q9X_PDA_USER) & 0xFFFFU) : 0U;
}

/*
 * may_debug
 * Q9 rule for Q$Dfork and Q$Dattach: a system-state program
 * cannot be debugged, a program of the superuser (module owner with user
 * number 0) only by the superuser.
 *
 * Parameters:
 *   entry  - primary module
 *   caller - debugger
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_PERMIT.
 */
uint32_t Q9X_DebugMayDebug(const Q9X_ModDirEntry *entry,
                           const Q9X_Process *caller)
{
    if ((entry->info.attributes & MOD_ATTR_SUPSTAT) != 0U)
        return Q9_ERR_PERMIT;
    if ((Q9X_PbGet32(entry->module, Q9X_MH_OWNER) & 0xFFFFU) == 0U &&
        user_of(caller) != 0U)
        return Q9_ERR_PERMIT;
    return Q9_ERR_OK;
}

/* ---- registers and breakpoints ------------------------------------------- */

/* Copy the child's registers into the debugger's buffer. */
static void save_regs(Q9X_Process *p)
{
    if (p->debug_regs != 0U)
        memcpy((void *)p->debug_regs, Q9X_TaskUserFrame(p), REGS_SIZE);
}

/*
 * load_regs
 * Take the registers from the debugger's buffer before the child runs:
 * the general registers, EIP and ESP, and the arithmetic flags.
 * The segment selectors are not taken from the buffer, so a debugger cannot give its child the
 * selectors of the system state.
 *
 * Parameters:
 *   p - debugged child
 * Returns:
 *   Nothing.
 */
static void load_regs(Q9X_Process *p)
{
    Q9X_TrapFrame *frame = Q9X_TaskUserFrame(p);
    Q9X_TrapFrame buffer;

    if (p->debug_regs == 0U)
        return;
    memcpy(&buffer, (const void *)p->debug_regs, REGS_SIZE);
    frame->edi = buffer.edi;
    frame->esi = buffer.esi;
    frame->ebp = buffer.ebp;
    frame->ebx = buffer.ebx;
    frame->edx = buffer.edx;
    frame->ecx = buffer.ecx;
    frame->eax = buffer.eax;
    frame->eip = buffer.eip;
    frame->eflags = (buffer.eflags & FLAGS_FROM_BUFFER) |
                    (frame->eflags & ~FLAGS_FROM_BUFFER);
    if (p->user_state)
        frame->user_esp = buffer.user_esp;
}

/* Put INT3 at every hard breakpoint (while the child runs). */
static void bp_write(Q9X_Process *p)
{
    uint32_t i;

    if (p->bp_written || p->bp_count == 0U)
        return;
    for (i = 0U; i < p->bp_count; ++i) {
        uint8_t *code = (uint8_t *)p->bp_addr[i];

        p->bp_save[i] = *code;
        *code = (uint8_t)BREAKPOINT_OPCODE;
    }
    p->bp_written = 1U;
}

/* Restore the code bytes under the hard breakpoints (reverse order, so
 * that an address given twice gets its first byte back). */
static void bp_remove(Q9X_Process *p)
{
    uint32_t i;

    if (!p->bp_written)
        return;
    for (i = p->bp_count; i != 0U; --i)
        *(uint8_t *)p->bp_addr[i - 1U] = p->bp_save[i - 1U];
    p->bp_written = 0U;
}

/* Whether an address is in the breakpoint list of a Q$Dexec block. */
static int bp_listed(const uint8_t *block, uint32_t address)
{
    uint32_t count = Q9X_PbGet16(block, Q9X_DEXEC_NBPTS);
    const uint8_t *list = (const uint8_t *)Q9X_PbGet32(block, Q9X_DEXEC_BPTS);
    uint32_t i;

    if (list == NULL)
        return 0;
    for (i = 0U; i < count; ++i) {
        if (Q9X_PbGet32(list, 4U * i) == address)
            return 1;
    }
    return 0;
}

/* ---- stopping a child ------------------------------------------------------ */

/*
 * stop
 * The child returns control to its debugger: its registers go into the
 * register buffer, the reason into the Q$Dexec block, it waits in the
 * state DEBUG (any wait it was in ends as with Q$Sspd), and the debugger
 * runs again.
 *
 * Parameters:
 *   child  - debugged process
 *   status - reason (Q9X_DBG_S_*)
 *   except - exception or signal (EXCEPT, CHILDSIG)
 *   exit   - exit status (EXIT, CHILDSIG)
 * Returns:
 *   Nothing.
 */
static void stop(Q9X_Process *child, uint32_t status, uint32_t except,
                 uint32_t exit)
{
    uint8_t *block = child->dexec_block;
    Q9X_Process *debugger = process_of(child->debugger_id);
    Q9X_TrapFrame *frame = Q9X_TaskUserFrame(child);

    bp_remove(child);
    frame->eflags &= ~EFLAGS_TF;
    save_regs(child);
    if (block != NULL) {
        Q9X_PbPut32(block, Q9X_DEXEC_STATUS, status);
        if (status == Q9X_DBG_S_EXCEPT || status == Q9X_DBG_S_CHILDSIG) {
            Q9X_PbPut32(block, Q9X_DEXEC_EXCEPT, except);
            Q9X_PbPut32(block, Q9X_DEXEC_ADDR, frame->eip);
        }
        if (status == Q9X_DBG_S_EXIT || status == Q9X_DBG_S_CHILDSIG)
            Q9X_PbPut32(block, Q9X_DEXEC_EXIT, exit);
    }
    child->dexec_block = NULL;
    child->debug_mode = Q9X_DBG_M_INACTV;
    child->debug_flags &= (uint8_t)~Q9X_DBG_F_RUNNING;
    child->debug_pending = 0U;
    (void)Q9X_TaskSuspend(child);
    child->state = Q9X_PROC_DEBUG;
    Q9X_TaskSync(child);
    if (debugger != NULL && debugger->dexec_child == child->id) {
        debugger->dexec_child = 0U;
        if (debugger->state == Q9X_PROC_SLEEPING)
            (void)Q9X_SchedWake(&Q9X_g.sched, debugger);
    }
}

/*
 * request_stop
 * Stop a child now, or, when it is running or inside a service, as soon
 * as it returns to its own code (it must not stop in the middle of a
 * service, where it may hold locks of the I/O system).
 *
 * Parameters:
 *   child  - debugged process
 *   status, except, exit - as for stop
 * Returns:
 *   Nothing.
 */
static void request_stop(Q9X_Process *child, uint32_t status, uint32_t except,
                         uint32_t exit)
{
    if (child == Q9X_g.sched.current || child->isr_depth > IN_SERVICE_DEPTH) {
        child->debug_pending = (uint8_t)(status + 1U);
        child->debug_except = except;
        child->debug_exit = exit;
        return;
    }
    stop(child, status, except, exit);
}

/* Release a debugged process from its debugger (no tracing, no
 * breakpoints, no pending stop). */
static void release(Q9X_Process *p)
{
    bp_remove(p);
    if (p->kstack != NULL || !p->user_state)
        Q9X_TaskUserFrame(p)->eflags &= ~EFLAGS_TF;
    p->debugger_id = 0U;
    p->debug_flags = 0U;
    p->debug_mode = Q9X_DBG_M_INACTV;
    p->debug_pending = 0U;
    p->dexec_block = NULL;
    p->bp_count = 0U;
}

/* ---- hooks called by the rest of the kernel ------------------------------ */

/* See q9x86_debug.h. */
void Q9X_DebugForkRequest(uint32_t regs, uint32_t fregs)
{
    fork_request.debugger = Q9X_g.sched.current;
    fork_request.regs = regs;
    fork_request.fregs = fregs;
}

/* See q9x86_debug.h. */
void Q9X_DebugForkDone(void)
{
    fork_request.debugger = NULL;
}

/* See q9x86_debug.h. */
int Q9X_DebugForkHook(Q9X_Process *child)
{
    Q9X_Process *cur = Q9X_g.sched.current;

    if (fork_request.debugger != NULL && fork_request.debugger == cur) {
        /* Q$Dfork: the child waits for its debugger; the buffer gets its
         * first registers. */
        fork_request.debugger = NULL;
        child->debugger_id = cur->id;
        child->debug_flags = Q9X_DBG_F_FORKED;
        child->debug_regs = fork_request.regs;
        child->debug_fregs = fork_request.fregs;
        child->state = Q9X_PROC_DEBUG;
        save_regs(child);
        return 1;
    }
    if (cur->debugger_id != 0U && (cur->debug_flags & Q9X_DBG_F_RUNNING) != 0U) {
        /* The new process of a debugged child is
         * suspended, the child stops (status FORK). */
        child->state = Q9X_PROC_SUSPENDED;
        cur->debug_pending = (uint8_t)(Q9X_DBG_S_FORK + 1U);
        return 1;
    }
    return 0;
}

/* See q9x86_debug.h. */
void Q9X_DebugSwitch(Q9X_Process *previous, Q9X_Process *next)
{
    if (previous != next && previous->bp_written)
        bp_remove(previous);
    if (next->debugger_id != 0U && next->debug_mode == Q9X_DBG_M_HARD &&
        (next->debug_flags & Q9X_DBG_F_RUNNING) != 0U)
        bp_write(next);
    if (next->dexec_child != 0U) {
        /* The debugger runs although its child did not stop: a signal
         * ended its wait. The child stops too (status PARENTSIG), so that
         * the two never run at the same time. */
        Q9X_Process *child = process_of(next->dexec_child);

        next->dexec_child = 0U;
        if (child != NULL && child->debugger_id == next->id &&
            (child->debug_flags & Q9X_DBG_F_RUNNING) != 0U) {
            if (child->dexec_block != NULL)
                Q9X_PbPut32(child->dexec_block, Q9X_DEXEC_STATUS,
                            Q9X_DBG_S_PARENTSIG);
            child->dexec_block = NULL;
            request_stop(child, Q9X_DBG_S_PARENTSIG, 0U, 0U);
        }
    }
}

/* See q9x86_debug.h. */
int Q9X_DebugUserReturn(void)
{
    Q9X_Process *cur = Q9X_g.sched.current;
    uint32_t status;

    if (cur->debug_pending == 0U)
        return 0;
    status = cur->debug_pending - 1U;
    cur->debug_pending = 0U;
    if (cur->debugger_id == 0U)
        return 0;
    stop(cur, status, cur->debug_except, cur->debug_exit);
    return 1;
}

/* See q9x86_debug.h. */
int Q9X_DebugFault(Q9X_Process *p, Q9X_TrapFrame *frame, uint32_t status)
{
    (void)frame;
    if (p->debugger_id == 0U || (p->debug_flags & Q9X_DBG_F_RUNNING) == 0U)
        return 0;
    stop(p, Q9X_DBG_S_EXCEPT, status, 0U);
    return 1;
}

/* See q9x86_debug.h. */
int Q9X_DebugExit(Q9X_Process *p, uint32_t status)
{
    if (p->debugger_id == 0U)
        return 0;
    p->debug_flags |= Q9X_DBG_F_ENDED;
    p->debug_exit = status;
    p->debug_pending = (uint8_t)(Q9X_DBG_S_EXIT + 1U);
    return 1;
}

/* See q9x86_debug.h. */
int Q9X_DebugSignal(Q9X_Process *target, uint32_t signal, int kill)
{
    if (signal == Q9X_SIG_WAKE)
        return target->state == Q9X_PROC_DEBUG; /* a stopped child stays */
    if (target->state == Q9X_PROC_DEBUG) {
        /* Stopped: a signal for its intercept routine waits until it
         * runs again; one that would end it is dropped, the debugger
         * decides about its end (Q$Dexit). */
        if (!kill)
            (void)Q9X_TaskQueueSignal(target, signal);
        return 1;
    }
    if (!kill)
        return 0;                       /* delivered, traced in the routine */
    request_stop(target, Q9X_DBG_S_CHILDSIG, signal, EXIT_SIGNALLED);
    if (target != Q9X_g.sched.current && target->isr_depth > IN_SERVICE_DEPTH)
        Q9X_TaskInterrupt(target, signal);  /* end its wait, as a signal does */
    return 1;
}

/* See q9x86_debug.h. */
void Q9X_DebugChained(Q9X_Process *p, Q9X_TrapFrame *frame)
{
    (void)frame;
    if (p->debugger_id != 0U)
        p->debug_pending = (uint8_t)(Q9X_DBG_S_CHAIN + 1U);
}

/* See q9x86_debug.h. */
void Q9X_DebugProcessEnd(Q9X_Process *p)
{
    uint32_t i;

    /* Its debugged processes: forked ones end, attached ones run on. */
    for (i = 0U; i < Q9X_g.procs.capacity; ++i) {
        Q9X_Process *q = &Q9X_g.procs.slots[i];
        int forked;

        if (q == p || q->state == Q9X_PROC_FREE || q->debugger_id != p->id)
            continue;
        forked = (q->debug_flags & Q9X_DBG_F_FORKED) != 0U;
        release(q);
        if (q->state == Q9X_PROC_DEAD || q->state == Q9X_PROC_ZOMBIE)
            continue;
        if (forked)
            Q9X_TaskKill(q, Q9_ERR_PRCABT);
        else if (q->state == Q9X_PROC_DEBUG)
            Q9X_SchedActivate(&Q9X_g.sched, q);
    }
    p->dexec_child = 0U;

    /* A debugged process that ends anyway (killed by its main thread or
     * the system): a debugger waiting for it is told. */
    if (p->debugger_id != 0U) {
        Q9X_Process *debugger = process_of(p->debugger_id);

        if (p->dexec_block != NULL) {
            Q9X_PbPut32(p->dexec_block, Q9X_DEXEC_STATUS, Q9X_DBG_S_EXIT);
            Q9X_PbPut32(p->dexec_block, Q9X_DEXEC_EXIT, p->exit_status);
        }
        if (debugger != NULL && debugger->dexec_child == p->id) {
            debugger->dexec_child = 0U;
            if (debugger->state == Q9X_PROC_SLEEPING)
                (void)Q9X_SchedWake(&Q9X_g.sched, debugger);
        }
        release(p);
    }
}

/* ---- traps ------------------------------------------------------------------ */

/*
 * debug_trap
 * Vector 1 (single step). For a child traced by Q$Dexec the trace
 * counter goes up; a pending signal stops it (status PARENTSIG), so does an address in
 * the breakpoint list (BRKPNT) and, in the modes SOFT and COUNT, the end
 * of the instruction count (FINISH; count 0 = no limit). A traced process
 * nobody waits for just loses the trap flag; any other single-step trap
 * goes to the process like other exceptions.
 *
 * Parameters:
 *   frame - register frame (user state for a traced child)
 * Returns:
 *   Nothing.
 */
static void debug_trap(Q9X_TrapFrame *frame)
{
    Q9X_Process *cur = Q9X_g.sched.current;
    uint8_t *block = cur->dexec_block;
    uint32_t count;

    if ((frame->cs & 3U) == 0U) {
        frame->eflags &= ~EFLAGS_TF;    /* never trace the kernel */
        return;
    }
    if (cur->debugger_id == 0U) {
        Q9X_TaskFault(frame);
        return;
    }
    if ((cur->debug_flags & Q9X_DBG_F_RUNNING) == 0U || block == NULL) {
        frame->eflags &= ~EFLAGS_TF;
        return;
    }
    Q9X_PbPut32(block, Q9X_DEXEC_TOTAL, Q9X_PbGet32(block, Q9X_DEXEC_TOTAL) + 1U);
    if (cur->signal_count != 0U) {
        stop(cur, Q9X_DBG_S_PARENTSIG, 0U, 0U);
        return;
    }
    if (bp_listed(block, frame->eip)) {
        stop(cur, Q9X_DBG_S_BRKPNT, 0U, 0U);
        return;
    }
    if (cur->debug_mode == Q9X_DBG_M_SOFT || cur->debug_mode == Q9X_DBG_M_COUNT) {
        count = Q9X_PbGet32(block, Q9X_DEXEC_NUM) - 1U;
        Q9X_PbPut32(block, Q9X_DEXEC_NUM, count);
        if (count == 0U)
            stop(cur, Q9X_DBG_S_FINISH, 0U, 0U);
    }
}

/*
 * breakpoint_trap
 * Vector 3 (INT3). A hard breakpoint of the running Q$Dexec stops the
 * child at the breakpoint address (status BRKPNT); any other INT3 goes
 * to the process like other exceptions.
 *
 * Parameters:
 *   frame - register frame
 * Returns:
 *   Nothing.
 */
static void breakpoint_trap(Q9X_TrapFrame *frame)
{
    Q9X_Process *cur = Q9X_g.sched.current;
    uint32_t i;

    if ((frame->cs & 3U) != 0U && cur->debugger_id != 0U && cur->bp_written) {
        for (i = 0U; i < cur->bp_count; ++i) {
            if (cur->bp_addr[i] == frame->eip - 1U) {
                frame->eip -= 1U;
                stop(cur, Q9X_DBG_S_BRKPNT, 0U, 0U);
                return;
            }
        }
    }
    Q9X_TaskFault(frame);
}

/* ---- services ------------------------------------------------------------- */

/*
 * svc_dexec
 * Q$Dexec: run a child waiting for the caller. The registers come from
 * the register buffer; mode HARD writes INT3 at up to 16 breakpoints
 * (more: QErr$Param) and runs at full speed, SOFT and COUNT trace every
 * instruction (instruction count in the block, 0 = no limit, plus the
 * breakpoint list in SOFT), INACTV runs without tracing. The caller
 * sleeps until the child stops; the block then holds the reason.
 *
 * Parameters:
 *   block   - parameter block (Q9X_DEXEC_*)
 *   context - unused
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_IPRCID (no child of the caller waiting),
 *   Q9_ERR_PRCABT (the child has ended), Q9_ERR_PARAM or Q9_ERR_BPADDR.
 */
static uint32_t svc_dexec(uint8_t *block, void *context)
{
    Q9X_Process *cur = Q9X_g.sched.current;
    Q9X_Process *child = process_of(Q9X_PbGet32(block, Q9X_DEXEC_ID));
    uint32_t mode = Q9X_PbGet32(block, Q9X_DEXEC_MODE);
    Q9X_TrapFrame *frame;
    uint32_t i;

    (void)context;
    if (child == NULL || child->debugger_id != cur->id)
        return Q9_ERR_IPRCID;
    if ((child->debug_flags & Q9X_DBG_F_ENDED) != 0U)
        return Q9_ERR_PRCABT;
    if (child->state != Q9X_PROC_DEBUG || mode > Q9X_DBG_M_COUNT)
        return mode > Q9X_DBG_M_COUNT ? Q9_ERR_PARAM : Q9_ERR_IPRCID;
    child->bp_count = 0U;
    if (mode == Q9X_DBG_M_HARD) {
        uint32_t count = Q9X_PbGet16(block, Q9X_DEXEC_NBPTS);
        const uint8_t *list = (const uint8_t *)Q9X_PbGet32(block, Q9X_DEXEC_BPTS);

        if (count > Q9X_DBG_BREAKPOINTS)
            return Q9_ERR_PARAM;
        if (count != 0U && list == NULL)
            return Q9_ERR_BPADDR;
        for (i = 0U; i < count; ++i)
            child->bp_addr[i] = Q9X_PbGet32(list, 4U * i);
        child->bp_count = (uint16_t)count;
    }
    load_regs(child);
    frame = Q9X_TaskUserFrame(child);
    if (mode == Q9X_DBG_M_SOFT || mode == Q9X_DBG_M_COUNT)
        frame->eflags |= EFLAGS_TF;
    else
        frame->eflags &= ~EFLAGS_TF;
    child->debug_mode = (uint8_t)mode;
    child->dexec_block = block;
    child->debug_flags |= Q9X_DBG_F_RUNNING;
    Q9X_PbPut32(block, Q9X_DEXEC_STATUS, Q9X_DBG_S_FINISH);
    cur->dexec_child = child->id;
    Q9X_SchedActivate(&Q9X_g.sched, child);
    Q9X_SchedSleep(&Q9X_g.sched, cur, 0U);
    return Q9_ERR_OK;
}

/*
 * svc_dexit
 * Q$Dexit: a child started with Q$Dfork ends (with the status of its
 * Q$Exit, or QErr$PrcAbt) and is collected at once when the caller is its
 * parent; an attached process runs on normally (or ends now, if it
 * called Q$Exit meanwhile).
 *
 * Parameters:
 *   block   - parameter block (Q9X_PROCID_ID)
 *   context - unused
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_IPRCID.
 */
static uint32_t svc_dexit(uint8_t *block, void *context)
{
    Q9X_Process *cur = Q9X_g.sched.current;
    Q9X_Process *child = process_of(Q9X_PbGet32(block, Q9X_PROCID_ID));
    int forked;
    int ended;
    uint32_t status;

    (void)context;
    if (child == NULL || child->debugger_id != cur->id)
        return Q9_ERR_IPRCID;
    forked = (child->debug_flags & Q9X_DBG_F_FORKED) != 0U;
    ended = (child->debug_flags & Q9X_DBG_F_ENDED) != 0U;
    status = ended ? child->debug_exit : Q9_ERR_PRCABT;
    release(child);
    if (forked || ended) {
        Q9X_TaskKill(child, status);
        Q9X_TaskCollect(child, cur->id);
    } else if (child->state == Q9X_PROC_DEBUG) {
        Q9X_SchedActivate(&Q9X_g.sched, child);
        Q9X_TaskSync(child);
    }
    return Q9_ERR_OK;
}

/*
 * svc_dattach
 * Q$Dattach: take over a running user-state process. Q9 rules: same
 * user or superuser, and the rules of Q$Dfork for its
 * program (0xA4). A process at its own code stops at once; one inside a
 * service runs on under trace until its first own instruction, the caller
 * sleeps meanwhile (an internal Q$Dexec for one instruction). Its registers are then in the buffer.
 * [PROVISIONAL] Processes with threads and processes already debugged
 * are refused (0xA4).
 *
 * Parameters:
 *   block   - parameter block (Q9X_DATTACH_*)
 *   context - unused
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_IPRCID or Q9_ERR_PERMIT.
 */
static uint32_t svc_dattach(uint8_t *block, void *context)
{
    Q9X_Process *cur = Q9X_g.sched.current;
    Q9X_Process *target = process_of(Q9X_PbGet32(block, Q9X_DATTACH_ID));
    uint32_t error;

    (void)context;
    if (target == NULL || target == cur || target == Q9X_g.sched.idle)
        return Q9_ERR_IPRCID;
    switch (target->state) {
    case Q9X_PROC_ACTIVE:
    case Q9X_PROC_SLEEPING:
    case Q9X_PROC_WAITING:
    case Q9X_PROC_SUSPENDED:
        break;
    default:
        return Q9_ERR_IPRCID;
    }
    if (!target->user_state || target->module_entry == NULL ||
        target->debugger_id != 0U || target->thread_of != 0U ||
        target->threads != 0U)
        return Q9_ERR_PERMIT;
    error = Q9X_DebugMayDebug((const Q9X_ModDirEntry *)target->module_entry, cur);
    if (error != Q9_ERR_OK)
        return error;
    if (user_of(cur) != 0U && user_of(cur) != user_of(target))
        return Q9_ERR_PERMIT;

    target->debugger_id = cur->id;
    target->debug_flags = 0U;
    target->debug_regs = Q9X_PbGet32(block, Q9X_DATTACH_REGS);
    target->debug_fregs = Q9X_PbGet32(block, Q9X_DATTACH_FREGS);
    if (target->isr_depth > IN_SERVICE_DEPTH) {
        memset(cur->attach_block, 0, sizeof(cur->attach_block));
        Q9X_PbPut32(cur->attach_block, Q9X_DEXEC_NUM, 1U);
        target->dexec_block = cur->attach_block;
        target->debug_mode = Q9X_DBG_M_COUNT;
        target->debug_flags |= Q9X_DBG_F_RUNNING;
        Q9X_TaskUserFrame(target)->eflags |= EFLAGS_TF;
        cur->dexec_child = target->id;
        Q9X_SchedSleep(&Q9X_g.sched, cur, 0U);
        return Q9_ERR_OK;
    }
    (void)Q9X_TaskSuspend(target);
    target->state = Q9X_PROC_DEBUG;
    save_regs(target);
    Q9X_TaskSync(target);
    return Q9_ERR_OK;
}

/* Install one service for callers in user state. */
static void install(uint32_t code, Q9X_SvcHandler handler)
{
    (void)Q9X_SvcSet(&Q9X_g.svc, Q9X_SVC_USER, code, (uint32_t)handler, 0U,
                     KERNEL_SERVICE_TAG, Q9X_SVC_EDITION, Q9X_SVC_EDITION);
}

/* See q9x86_debug.h. */
void Q9X_DebugInstall(void)
{
    install(Q9_SVC_DEXEC, svc_dexec);
    install(Q9_SVC_DEXIT, svc_dexit);
    install(Q9_SVC_DATTACH, svc_dattach);
    Q9X_TrapSetHandler((uint8_t)VEC_DEBUG, debug_trap);
    Q9X_TrapSetHandler((uint8_t)VEC_BREAKPOINT, breakpoint_trap);
}
