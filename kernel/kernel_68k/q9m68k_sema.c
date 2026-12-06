//-------------------------------------------------------------------------------------------------
// File:         q9m68k_sema.c
//
// Description:  Q$Sema (callcode $62): the contended part of semaphores. User code takes a
//               free semaphore itself with "tas" and releases it itself; it calls the kernel
//               only when the semaphore is taken (P) or when someone waits for it (V). After
//               waking up, the user code tries its "tas" again, so V only has to wake the first
//               waiter; it does not hand the semaphore over.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-12-06| 0.11| Delegate queue length inc/dec and op constants to kernel_common/q9k_sema | gud
//---------+-----+--------------------------------------------------------------------------+------
//
// Q$Sema    in:  D0.l = semaphore (A0 holds it too), D1.w = operation: 1 = P, 2 = V
//           out: nothing; error: carry set, D1.w = error number
//
// Semaphore record: +0 value (free/taken, "tas" by user code), +4 use count (user code),
// +8 first waiter, +12 last waiter, +16 queue length, +20 owner. The waiting processes are
// chained through the same descriptor field as the active queue: a process is in only one
// queue at a time, and while it waits for a semaphore it is not ready to run.

#include "q9m68k_config.h"
#include "q9k_sema.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;

extern int    Q9M_ProcAProc(Q9_u32 desc, Q9_u16 *outError);      // q9m68k_procapi.c
extern Q9_u32 Q9M_SchedFirstPick(void);                          // q9m68k_sched.c

// State of a process waiting in a semaphore queue: 'p', next to 'w' (wait) and 's' (sleep).
#ifndef Q9M_PROCDESC_STATE_OFF
#define Q9M_PROCDESC_STATE_OFF 0x1DUL
#endif
#define Q9M_PROCDESC_STATE_SEMA 'p'

#ifndef Q9M_SetU8
static void Q9M_SetU8(Q9_u32 addr, unsigned char value) { *(volatile unsigned char *)addr = value; }
#endif

#ifndef Q9M_E_BPADDR
#define Q9M_E_BPADDR 0xD2U
#endif
#ifndef Q9M_E_UNKSVC
#define Q9M_E_UNKSVC 0xD0U
#endif

#ifndef Q9_D_PROC
#define Q9_D_PROC 0x04CUL
#endif

// Chain field in the process descriptor, shared with the active queue.
#ifndef Q9M_READYQ_NEXT_OFF
#define Q9M_READYQ_NEXT_OFF 0x30UL
#endif

// Field offsets of the semaphore record. A 64-bit test host overrides them (Q9_u32 is eight
// bytes wide there).
#ifndef Q9M_SEMA_OFF_VALUE
#define Q9M_SEMA_OFF_VALUE   0UL   // free/taken, set by user code with "tas"
#define Q9M_SEMA_OFF_LOCK    4UL   // use count, kept by user code
#define Q9M_SEMA_OFF_QNEXT   8UL   // first waiter
#define Q9M_SEMA_OFF_QPREV  12UL   // last waiter
#define Q9M_SEMA_OFF_LENGTH 16UL   // queue length
#define Q9M_SEMA_OFF_OWNER  20UL   // current owner
#endif

#define Q9M_SEMA_P ((Q9_u32)Q9K_SEMA_OP_P)
#define Q9M_SEMA_V ((Q9_u32)Q9K_SEMA_OP_V)

// Scratch cells for the assembler bridge (after Q$GBlkMp at $1B58..$1B7F).
#ifndef Q9M_SEMA_SCRATCH_PTR
#define Q9M_SEMA_SCRATCH_PTR   0x1B80UL // Q9_u32: D0.l in
#define Q9M_SEMA_SCRATCH_OP    0x1B84UL // Q9_u32: D1.w in
#define Q9M_SEMA_SCRATCH_ERROR 0x1B88UL // Q9_u32: D1.w out on error
#define Q9M_SEMA_SCRATCH_OK    0x1B8CUL // Q9_u32: 0/1
#define Q9M_SEMA_SCRATCH_SLEEP 0x1B90UL // Q9_u32: 1 = caller must wait
#define Q9M_SEMA_SCRATCH_NEXT  0x1B94UL // Q9_u32: next process (P)
#endif

#ifndef Q9M_CELL_ACCESSORS_PROVIDED
static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SemaEnqueue
// Description:  Appends a process at the end of the wait queue (first come, first served).
// Parameter:    Q9_u32 sema                      semaphore record
//               Q9_u32 desc                      process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SemaEnqueue(Q9_u32 sema, Q9_u32 desc)
{
    Q9_u32 tail = Q9M_GetU32(sema + Q9M_SEMA_OFF_QPREV);

    Q9M_SetU32(desc + Q9M_READYQ_NEXT_OFF, 0UL);   // last in the chain

    if (tail == 0UL) {
        Q9M_SetU32(sema + Q9M_SEMA_OFF_QNEXT, desc);
    } else {
        Q9M_SetU32(tail + Q9M_READYQ_NEXT_OFF, desc);
    }
    Q9M_SetU32(sema + Q9M_SEMA_OFF_QPREV, desc);
    Q9M_SetU32(sema + Q9M_SEMA_OFF_LENGTH,
               (Q9_u32)q9k_sema_qlen_inc((uint32_t)Q9M_GetU32(sema + Q9M_SEMA_OFF_LENGTH)));
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SemaDequeue
// Description:  Takes the first waiter out of the queue.
// Parameter:    Q9_u32 sema                      semaphore record
// Return:       Q9_u32                           process descriptor, 0 if nobody waits
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_SemaDequeue(Q9_u32 sema)
{
    Q9_u32 head = Q9M_GetU32(sema + Q9M_SEMA_OFF_QNEXT);
    Q9_u32 next;

    if (head == 0UL)
        return 0UL;

    next = Q9M_GetU32(head + Q9M_READYQ_NEXT_OFF);
    Q9M_SetU32(sema + Q9M_SEMA_OFF_QNEXT, next);
    if (next == 0UL)
        Q9M_SetU32(sema + Q9M_SEMA_OFF_QPREV, 0UL);   // queue empty
    Q9M_SetU32(head + Q9M_READYQ_NEXT_OFF, 0UL);

    {
        Q9_u32 length = Q9M_GetU32(sema + Q9M_SEMA_OFF_LENGTH);
        Q9M_SetU32(sema + Q9M_SEMA_OFF_LENGTH,
                   (Q9_u32)q9k_sema_qlen_dec((uint32_t)length));
    }
    return head;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSemaImpl
// Description:  Bridge for Q$Sema. P only decides that the caller must wait; the process switch
//               needs an exception frame and happens on the assembler side, which then calls
//               Q9M_SysSemaWaitImpl. V wakes the first waiter; nobody waiting is no error,
//               because the situation can change between the user code's check and the call.
// Parameter:    none (scratch cells)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSemaImpl(void)
{
    Q9_u32 sema = Q9M_GetU32(Q9M_SEMA_SCRATCH_PTR);
    Q9_u32 op   = Q9M_GetU32(Q9M_SEMA_SCRATCH_OP);
    Q9_u32 self = Q9M_GetU32(Q9_D_PROC);

    Q9M_SetU32(Q9M_SEMA_SCRATCH_OK, 0UL);
    Q9M_SetU32(Q9M_SEMA_SCRATCH_SLEEP, 0UL);

    if (sema == 0UL) {
        Q9M_SetU32(Q9M_SEMA_SCRATCH_ERROR, Q9M_E_BPADDR);
        return;
    }

    switch (op) {
    case Q9M_SEMA_P:
        if (self == 0UL) {
            // No running process to put to sleep; cannot happen in normal operation.
            Q9M_SetU32(Q9M_SEMA_SCRATCH_ERROR, Q9M_E_BPADDR);
            return;
        }
        // Only decide here. Queueing must wait until the assembler side has saved the
        // registers and the stack pointer of the caller, else the waiter would resume with a
        // stale stack pointer.
        Q9M_SetU32(Q9M_SEMA_SCRATCH_SLEEP, 1UL);
        Q9M_SetU32(Q9M_SEMA_SCRATCH_OK, 1UL);
        break;

    case Q9M_SEMA_V:
        {
            Q9_u32 waiter = Q9M_SemaDequeue(sema);
            if (waiter != 0UL) {
                Q9_u16 err = 0U;
                if (!Q9M_ProcAProc(waiter, &err)) {
                    Q9M_SetU32(Q9M_SEMA_SCRATCH_ERROR, (Q9_u32)err);
                    return;
                }
            }
            Q9M_SetU32(Q9M_SEMA_SCRATCH_OK, 1UL);
        }
        break;

    default:
        // Only P and V reach the kernel; initializing and ending a semaphore is done by the
        // library without a call.
        Q9M_SetU32(Q9M_SEMA_SCRATCH_ERROR, Q9M_E_UNKSVC);
        break;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSemaWaitImpl
// Description:  Second part of P, called after the registers of the caller are saved. The
//               caller goes to the semaphore queue, not to the sleep list: both chain through
//               the same field, and a process in both would break both lists.
// Parameter:    none (scratch cells)
// Return:       void; Q9M_SEMA_SCRATCH_NEXT receives the next ready process (0 = none, then
//               the assembler side can only go idle)
//-------------------------------------------------------------------------------------------------
void Q9M_SysSemaWaitImpl(void)
{
    Q9_u32 sema = Q9M_GetU32(Q9M_SEMA_SCRATCH_PTR);
    Q9_u32 self = Q9M_GetU32(Q9_D_PROC);

    Q9M_SemaEnqueue(sema, self);
    Q9M_SetU8(self + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_SEMA);
    Q9M_SetU32(Q9M_SEMA_SCRATCH_NEXT, Q9M_SchedFirstPick());
}
