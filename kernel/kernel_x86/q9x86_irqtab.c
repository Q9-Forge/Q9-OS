//-------------------------------------------------------------------------------------------------
// File:         q9x86_irqtab.c
//
// Description:  Q$Irq: interrupt routine lists of device drivers and system modules on Q9/x86.
//               Delegates priority-ordered table management, conflict checks, add/remove and
//               vector dispatch to kernel_common/q9k_irqtab while keeping x86 register-ABI
//               dispatch (Q9X_NativeIrq) and the Q9X_OG_IRQ_TABLE_PTR publication local.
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
// 26-12-07| 0.12| Delegate table management and dispatch to kernel_common/q9k_irqtab       | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_irqtab.h"
#include "q9x86_console.h"
#include "q9x86_errno.h"
#include "q9x86_sysglob.h"

/*
 * Rules enforced by kernel_common/q9k_irqtab:
 *   - priority 0 claims a vector exclusively: it is refused when any
 *     routine is installed, and nothing can be added after it;
 *   - two routines of priority 1 cannot share a vector;
 *   - routines are called in ascending priority until one does not
 *     answer QErr$NotMe;
 *   - a routine is removed by entry 0 and identified by its statics.
 * Deviation (provisional): the routines run with interrupts disabled on
 * the kernel stack of the interrupted process instead of a separate
 * interrupt stack with interrupts enabled.
 */

#define Q9X_IRQ_MAX_ENTRIES 64U

static uint8_t *end_node;                   /* shared last node in os_globals layout */
static Q9K_IrqEntry irq_slots[Q9X_IRQ_MAX_ENTRIES];
static Q9K_IrqTable irq_table;

/* Dispatch context passed from Q9X_IrqPoll to irq_dispatch_x86. */
typedef struct {
    Q9X_TrapFrame *frame;
    uint32_t vector;
    int is_irq;
} Q9X_IrqPollCtx;

//-------------------------------------------------------------------------------------------------
// Function:     irq_dispatch_x86
// Description:  x86 native ABI dispatch callback invoked by q9k_irqtab_dispatch for each
//               registered handler on the active vector. Hardware vectors receive their statics
//               in EAX and EBX; all others receive EAX of the interrupted context.
// Parameter:    const Q9K_IrqEntry *entry        installed IRQ table entry
//               void *ctx                        pointer to Q9X_IrqPollCtx
// Return:       int                              1 when the handler claimed the interrupt, else 0
//-------------------------------------------------------------------------------------------------
static int irq_dispatch_x86(const Q9K_IrqEntry *entry, void *ctx)
{
    const Q9X_IrqPollCtx *p = (const Q9X_IrqPollCtx *)ctx;
    uint32_t routine = (uint32_t)entry->service;
    uint32_t statics = (uint32_t)entry->data;

    return Q9X_NativeIrq(routine, statics,
                         p->is_irq ? statics : p->frame->eax,
                         p->frame, p->vector) != Q9_ERR_NOTME;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_IrqTableInit
// Description:  Initialize the shared Q9K_IrqTable backing store, allocate the os_globals end
//               node, point every os_globals vector slot at it, and publish the table address
//               at Q9X_OG_IRQ_TABLE_PTR.
// Parameter:    void                             no parameter
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_MEMFUL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_IrqTableInit(void)
{
    uint32_t vector;

    end_node = Q9X_KAlloc(Q9X_IRQN_SIZE);
    if (end_node == NULL || Q9X_g.os_globals == NULL)
        return Q9_ERR_MEMFUL;
    /* Its statics are its own address, so no Q$Irq removal matches it. */
    Q9X_PbPut32(end_node, Q9X_IRQN_STATICS, (uint32_t)end_node);
    Q9X_PbPut16(end_node, Q9X_IRQN_PRIORITY, (uint16_t)Q9X_IRQN_LAST);
    for (vector = 0U; vector < Q9X_IRQ_VECTORS; ++vector)
        Q9X_PbPut32(Q9X_g.os_globals, Q9X_OG_IRQ_TABLE + 4U * vector,
                    (uint32_t)end_node);
    Q9X_OsGlobalsPut32(Q9X_OG_IRQ_TABLE_PTR,
                       (uint32_t)(Q9X_g.os_globals + Q9X_OG_IRQ_TABLE));
    return q9k_irqtab_init(&irq_table, irq_slots, Q9X_IRQ_MAX_ENTRIES);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_IrqService
// Description:  Q$Irq: install (entry != 0) or remove (entry 0) an interrupt routine. Only the low
//               byte of the vector number counts.
// Parameter:    uint8_t *block                   parameter block (Q9X_IRQ_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_VCTBSY, Q9_ERR_PARAM or
//                                                Q9_ERR_MEMFUL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_IrqService(uint8_t *block, void *context)
{
    uint32_t vector = Q9X_PbGet16(block, Q9X_IRQ_VECTOR) & 0xFFU;
    uint32_t entry = Q9X_PbGet32(block, Q9X_IRQ_ENTRY);
    uint32_t statics = Q9X_PbGet32(block, Q9X_IRQ_STATICS);
    uint16_t priority = Q9X_PbGet16(block, Q9X_IRQ_PRIORITY);
    Q9K_IrqEntry item;

    (void)context;
    if (end_node == NULL)
        return Q9_ERR_UNKSVC;
#ifdef Q9X_TRACE
    Q9X_KPrintf("Q9X: trace: Q$Irq vector %x priority %u routine %08x "
                "statics %08x\n", vector, (uint32_t)priority, entry, statics);
#endif
    if (entry == 0U)
        return q9k_irqtab_remove(&irq_table, vector, (uintptr_t)0U,
                                 (uintptr_t)statics);
    item.vector = vector;
    item.priority = priority;
    item.flags = 0U;
    item.service = (uintptr_t)entry;
    item.data = (uintptr_t)statics;
    item.port = (uintptr_t)0U;
    return q9k_irqtab_add(&irq_table, &item);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_IrqPoll
// Description:  Call the routines installed for a vector in priority order until one claims the
//               interrupt (result other than QErr$NotMe).
// Parameter:    Q9X_TrapFrame *frame             register frame of the interrupted context
//               uint32_t vector                  vector number
// Return:       int                              Q9X_IRQ_NONE, Q9X_IRQ_HANDLED or
//                                                Q9X_IRQ_UNCLAIMED.
//-------------------------------------------------------------------------------------------------
int Q9X_IrqPoll(Q9X_TrapFrame *frame, uint32_t vector)
{
    Q9X_IrqPollCtx ctx;

    if (end_node == NULL)
        return Q9X_IRQ_NONE;
    ctx.frame = frame;
    ctx.vector = vector;
    ctx.is_irq = vector >= Q9X_VEC_IRQ_BASE &&
        vector < Q9X_VEC_IRQ_BASE + Q9X_VEC_IRQ_COUNT;
    return q9k_irqtab_dispatch(&irq_table, vector & 0xFFU,
                               irq_dispatch_x86, &ctx);
}
