//-------------------------------------------------------------------------------------------------
// File:         q9x86_irqtab.c
//
// Description:  Q$Irq: interrupt routine lists of device drivers and system modules, kept in the
//               Q9/x86 layout (one list per vector at Q9X_OG_IRQ_TABLE, 14-byte nodes sorted
//               by priority, a shared end node of priority 0xFFFF), and the call of these routines
//               when the vector is raised.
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

#include "q9x86_irqtab.h"
#include "q9x86_console.h"
#include "q9x86_errno.h"
#include "q9x86_sysglob.h"

/*
 * Rules taken over from the Q9 interface:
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

static uint8_t *end_node;       /* shared last node of every list */

//-------------------------------------------------------------------------------------------------
// Function:     node_next
// Description:  Next node of a routine list.
// Parameter:    const uint8_t *node              directory node
// Return:       uint8_t *                        next node
//-------------------------------------------------------------------------------------------------
static uint8_t *node_next(const uint8_t *node)
{
    return (uint8_t *)Q9X_PbGet32(node, Q9X_IRQN_NEXT);
}

//-------------------------------------------------------------------------------------------------
// Function:     node_priority
// Description:  Priority of a routine list node.
// Parameter:    const uint8_t *node              directory node
// Return:       uint16_t                         priority
//-------------------------------------------------------------------------------------------------
static uint16_t node_priority(const uint8_t *node)
{
    return Q9X_PbGet16(node, Q9X_IRQN_PRIORITY);
}

//-------------------------------------------------------------------------------------------------
// Function:     list_head
// Description:  First node of a vector's list.
// Parameter:    uint32_t vector                  interrupt vector
// Return:       uint8_t *                        first node
//-------------------------------------------------------------------------------------------------
static uint8_t *list_head(uint32_t vector)
{
    return (uint8_t *)Q9X_PbGet32(Q9X_g.os_globals,
                                  Q9X_OG_IRQ_TABLE + 4U * vector);
}

//-------------------------------------------------------------------------------------------------
// Function:     link_after
// Description:  Make node follow prev (prev NULL: node becomes the list head).
// Parameter:    uint32_t vector                  interrupt vector
//               uint8_t *prev                    node before, NULL = list head
//               uint8_t *node                    directory node
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void link_after(uint32_t vector, uint8_t *prev, uint8_t *node)
{
    if (prev == NULL)
        Q9X_PbPut32(Q9X_g.os_globals, Q9X_OG_IRQ_TABLE + 4U * vector,
                    (uint32_t)node);
    else
        Q9X_PbPut32(prev, Q9X_IRQN_NEXT, (uint32_t)node);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_IrqTableInit
// Description:  Allocate the end node, let every vector's list consist of it alone and publish the
//               table address at Q9X_OG_IRQ_TABLE_PTR.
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
        link_after(vector, NULL, end_node);
    Q9X_OsGlobalsPut32(Q9X_OG_IRQ_TABLE_PTR,
                       (uint32_t)(Q9X_g.os_globals + Q9X_OG_IRQ_TABLE));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     irq_install
// Description:  Insert a routine into a vector's list according to its priority.
// Parameter:    uint32_t vector                  vector number (from the Q$Irq block)
//               uint16_t priority                priority of the routine (from the Q$Irq block)
//               uint32_t entry                   address of the routine
//               uint32_t statics                 static storage, passed in EBX
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_VCTBSY or Q9_ERR_MEMFUL.
//-------------------------------------------------------------------------------------------------
static uint32_t irq_install(uint32_t vector, uint16_t priority,
                            uint32_t entry, uint32_t statics)
{
    uint8_t *prev = NULL;
    uint8_t *node = list_head(vector);
    uint8_t *added;

    /* Skip leading end-priority nodes that are not the last one. */
    while (node_priority(node) == Q9X_IRQN_LAST && node_next(node) != NULL) {
        prev = node;
        node = node_next(node);
    }
    if (priority != Q9X_IRQN_LAST) {
        uint16_t first = node_priority(node);

        if (first == 0U || (first == 1U && priority == 1U) ||
            (priority == 0U && node_next(node) != NULL))
            return Q9_ERR_VCTBSY;
    }

    added = Q9X_KAlloc(Q9X_IRQN_SIZE);
    if (added == NULL)
        return Q9_ERR_MEMFUL;
    Q9X_PbPut32(added, Q9X_IRQN_ENTRY, entry);
    Q9X_PbPut32(added, Q9X_IRQN_STATICS, statics);
    Q9X_PbPut16(added, Q9X_IRQN_PRIORITY, priority);

    /* Ordinary priorities: behind all routines of equal or lower value. */
    if (priority != 0U && priority != Q9X_IRQN_LAST) {
        while (node_priority(node) <= priority) {
            prev = node;
            node = node_next(node);
        }
    }
    Q9X_PbPut32(added, Q9X_IRQN_NEXT, (uint32_t)node);
    link_after(vector, prev, added);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     irq_remove
// Description:  Take the routine with the given statics out of a vector's list.
// Parameter:    uint32_t vector                  vector number
//               uint32_t statics                 statics the routine was installed with
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_PARAM when no such routine is
//                                                installed.
//-------------------------------------------------------------------------------------------------
static uint32_t irq_remove(uint32_t vector, uint32_t statics)
{
    uint8_t *prev = NULL;
    uint8_t *node = list_head(vector);

    while (node_next(node) != NULL &&
           Q9X_PbGet32(node, Q9X_IRQN_STATICS) != statics) {
        prev = node;
        node = node_next(node);
    }
    if (Q9X_PbGet32(node, Q9X_IRQN_STATICS) != statics)
        return Q9_ERR_PARAM;
    link_after(vector, prev, node_next(node));
    return Q9X_ArenaFree(&Q9X_g.arena, node,
                         (Q9X_IRQN_SIZE + Q9X_ARENA_GRANULE - 1U)
                         & ~(Q9X_ARENA_GRANULE - 1U));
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

    (void)context;
    if (end_node == NULL)
        return Q9_ERR_UNKSVC;
#ifdef Q9X_TRACE
    Q9X_KPrintf("Q9X: trace: Q$Irq vector %x priority %u routine %08x "
                "statics %08x\n", vector,
                (uint32_t)Q9X_PbGet16(block, Q9X_IRQ_PRIORITY), entry, statics);
#endif
    if (entry == 0U)
        return irq_remove(vector, statics);
    return irq_install(vector, Q9X_PbGet16(block, Q9X_IRQ_PRIORITY),
                       entry, statics);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_IrqPoll
// Description:  Call the routines installed for a vector in list order until one claims the
//               interrupt (result other than QErr$NotMe). Routines of the hardware vectors get
//               their statics in EAX and EBX (PIC dispatch), all others EAX of the interrupted
//               context.
// Parameter:    Q9X_TrapFrame *frame             register frame of the interrupted context
//               uint32_t vector                  vector number
// Return:       int                              Q9X_IRQ_NONE, Q9X_IRQ_HANDLED or
//                                                Q9X_IRQ_UNCLAIMED.
//-------------------------------------------------------------------------------------------------
int Q9X_IrqPoll(Q9X_TrapFrame *frame, uint32_t vector)
{
    uint8_t *node;
    int is_irq = vector >= Q9X_VEC_IRQ_BASE &&
        vector < Q9X_VEC_IRQ_BASE + Q9X_VEC_IRQ_COUNT;
    int called = 0;

    if (end_node == NULL)
        return Q9X_IRQ_NONE;
    for (node = list_head(vector & 0xFFU); node != NULL && node != end_node;
         node = node_next(node)) {
        uint32_t entry = Q9X_PbGet32(node, Q9X_IRQN_ENTRY);
        uint32_t statics = Q9X_PbGet32(node, Q9X_IRQN_STATICS);

        if (entry == 0U)
            continue;
        called = 1;
        if (Q9X_NativeIrq(entry, statics, is_irq ? statics : frame->eax,
                          frame, vector) != Q9_ERR_NOTME)
            return Q9X_IRQ_HANDLED;
    }
    return called ? Q9X_IRQ_UNCLAIMED : Q9X_IRQ_NONE;
}
