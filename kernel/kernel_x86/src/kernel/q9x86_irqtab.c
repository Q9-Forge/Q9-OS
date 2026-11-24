/*
 * File:        q9x86_irqtab.c
 * Description: Q$Irq: interrupt routine lists of device drivers and
 *              system modules, kept in the Q9/x86 layout (one list
 *              per vector at system globals +0xB18, 14-byte nodes sorted
 *              by priority, a shared end node of priority 0xFFFF), and
 *              the call of these routines when the vector is raised.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-15
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-15  fbl   Initial version.
 *   2    2026-11-15  fbl   Diagnostic build: Q$Irq calls are logged.
 */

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

/* Fields of a node (unaligned by layout). */
static uint8_t *node_next(const uint8_t *node)
{
    return (uint8_t *)Q9X_PbGet32(node, Q9X_IRQN_NEXT);
}

static uint16_t node_priority(const uint8_t *node)
{
    return Q9X_PbGet16(node, Q9X_IRQN_PRIORITY);
}

/* First node of a vector's list. */
static uint8_t *list_head(uint32_t vector)
{
    return (uint8_t *)Q9X_PbGet32(Q9X_g.os_globals,
                                  Q9X_OG_IRQ_TABLE + 4U * vector);
}

/* Make node follow prev (prev NULL: node becomes the list head). */
static void link_after(uint32_t vector, uint8_t *prev, uint8_t *node)
{
    if (prev == NULL)
        Q9X_PbPut32(Q9X_g.os_globals, Q9X_OG_IRQ_TABLE + 4U * vector,
                    (uint32_t)node);
    else
        Q9X_PbPut32(prev, Q9X_IRQN_NEXT, (uint32_t)node);
}

/*
 * Q9X_IrqTableInit
 * Allocate the end node, let every vector's list consist of it alone and
 * publish the table address at globals +0xA90.
 *
 * Parameters:
 *   None.
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_MEMFUL.
 */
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

/*
 * irq_install
 * Insert a routine into a vector's list according to its priority.
 *
 * Parameters:
 *   vector, priority, entry, statics - from the Q$Irq block
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_VCTBSY or Q9_ERR_MEMFUL.
 */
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

/*
 * irq_remove
 * Take the routine with the given statics out of a vector's list.
 *
 * Parameters:
 *   vector  - vector number
 *   statics - statics the routine was installed with
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_PARAM when no such routine is installed.
 */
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

/*
 * Q9X_IrqService
 * Q$Irq: install (entry != 0) or remove (entry 0) an interrupt routine.
 * Only the low byte of the vector number counts.
 *
 * Parameters:
 *   block   - parameter block (Q9X_IRQ_*)
 *   context - unused
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_VCTBSY, Q9_ERR_PARAM or Q9_ERR_MEMFUL.
 */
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

/*
 * Q9X_IrqPoll
 * Call the routines installed for a vector in list order until one
 * claims the interrupt (result other than QErr$NotMe). Routines of the
 * hardware vectors get their statics in EAX and EBX (PIC dispatch), all
 * others EAX of the interrupted context.
 *
 * Parameters:
 *   frame  - register frame of the interrupted context
 *   vector - vector number
 * Returns:
 *   Q9X_IRQ_NONE, Q9X_IRQ_HANDLED or Q9X_IRQ_UNCLAIMED.
 */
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
