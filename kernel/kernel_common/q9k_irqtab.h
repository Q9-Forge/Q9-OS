/*-------------------------------------------------------------------------------------------------
 * File:         q9k_irqtab.h
 *
 * Description:  Target-independent, priority-ordered interrupt polling table (Q$Irq semantics)
 *               shared across Q9-OS kernels. Stores caller-backed entries sorted by vector and
 *               ascending priority with stable FIFO ordering for equal priorities, enforces
 *               exclusive priority-0 and single priority-1 rules, and supports compact removal,
 *               per-vector lookup/counting, and claim-on-first-match dispatch.
 *               Plain C89/C11, supports external and header-only linkage (see q9k_base.h).
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Initial version (21st kernel_common component)                           | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_IRQTAB_H
#define Q9K_IRQTAB_H

#include "q9k_base.h"
#include "q9k_errno.h"

/* Priority sentinel (lowest priority / end-of-list priority). */
#define Q9K_IRQ_PRIO_EXCLUSIVE 0U
#define Q9K_IRQ_PRIO_HIGH      1U
#define Q9K_IRQ_PRIO_LAST      0xFFFFU

/* Results of q9k_irqtab_dispatch. */
#define Q9K_IRQ_NONE           0 /* no handler installed for the vector */
#define Q9K_IRQ_HANDLED        1 /* a handler claimed the interrupt */
#define Q9K_IRQ_UNCLAIMED      2 /* every handler declined the interrupt */

/* One installed interrupt polling entry. */
typedef struct Q9K_IrqEntry {
    uint32_t  vector;   /* interrupt vector number */
    uint16_t  priority; /* 0 = exclusive, 1 = single high, lower runs first */
    uint16_t  flags;    /* optional target or driver flags */
    uintptr_t service;  /* handler routine address or opaque handle (non-zero) */
    uintptr_t data;     /* driver static storage or context handle */
    uintptr_t port;     /* optional device register base or port handle */
} Q9K_IrqEntry;

/* Caller-backed priority-ordered interrupt polling table. */
typedef struct Q9K_IrqTable {
    Q9K_IrqEntry *entries;
    uint32_t      capacity;
    uint32_t      count;
} Q9K_IrqTable;

/* Dispatch callback: return non-zero when the handler claims the interrupt, 0 otherwise. */
typedef int (*Q9K_IrqDispatchFn)(const Q9K_IrqEntry *entry, void *ctx);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_irqtab_init
 * Description:  Initializes an interrupt polling table with caller-supplied backing storage.
 * Parameter:    Q9K_IrqTable *tab                table to initialize
 *               Q9K_IrqEntry *entries            backing array of at least capacity elements
 *               uint32_t capacity                maximum number of entries
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_irqtab_init(Q9K_IrqTable *tab, Q9K_IrqEntry *entries, uint32_t capacity);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_irqtab_add
 * Description:  Inserts a handler entry into the table sorted by (vector, priority) ascending,
 *               preserving registration order among entries with identical vector and priority.
 *               Enforces exclusive priority 0 and single priority 1 per vector.
 * Parameter:    Q9K_IrqTable *tab                interrupt polling table
 *               const Q9K_IrqEntry *entry        entry to install (service must be non-zero)
 * Return:       uint32_t                         Q9K_ERR_OK, Q9K_ERR_PARAM, Q9K_ERR_VCTBSY,
 *                                                or Q9K_ERR_MEMFUL
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_irqtab_add(Q9K_IrqTable *tab, const Q9K_IrqEntry *entry);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_irqtab_remove
 * Description:  Removes the first entry matching vector and data (and service, when service is
 *               non-zero), compacting subsequent entries while preserving their relative order.
 * Parameter:    Q9K_IrqTable *tab                interrupt polling table
 *               uint32_t vector                  interrupt vector number
 *               uintptr_t service                routine handle to match, or 0 to match by data
 *               uintptr_t data                   driver static storage / context handle
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_irqtab_remove(Q9K_IrqTable *tab, uint32_t vector,
                                   uintptr_t service, uintptr_t data);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_irqtab_count
 * Description:  Counts the number of entries currently installed for a vector.
 * Parameter:    const Q9K_IrqTable *tab          interrupt polling table (NULL returns 0)
 *               uint32_t vector                  interrupt vector number
 * Return:       uint32_t                         number of matching entries
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_irqtab_count(const Q9K_IrqTable *tab, uint32_t vector);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_irqtab_find
 * Description:  Returns the index-th (0-based, priority-ordered) entry installed for a vector.
 * Parameter:    const Q9K_IrqTable *tab          interrupt polling table
 *               uint32_t vector                  interrupt vector number
 *               uint32_t index                   0-based position within the vector's handlers
 * Return:       const Q9K_IrqEntry *             matching entry pointer, or NULL if not found
 *-------------------------------------------------------------------------------------------------*/
Q9K_API const Q9K_IrqEntry *q9k_irqtab_find(const Q9K_IrqTable *tab,
                                            uint32_t vector, uint32_t index);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_irqtab_dispatch
 * Description:  Invokes fn for every handler registered on vector in ascending priority order
 *               until one returns non-zero (claimed).
 * Parameter:    const Q9K_IrqTable *tab          interrupt polling table
 *               uint32_t vector                  interrupt vector number
 *               Q9K_IrqDispatchFn fn             caller dispatch adapter
 *               void *ctx                        opaque context forwarded to fn
 * Return:       int                              Q9K_IRQ_NONE, Q9K_IRQ_HANDLED, or
 *                                                Q9K_IRQ_UNCLAIMED
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_irqtab_dispatch(const Q9K_IrqTable *tab, uint32_t vector,
                                Q9K_IrqDispatchFn fn, void *ctx);

#ifdef Q9K_HEADER_ONLY
#include "q9k_irqtab.c"
#endif

#endif /* Q9K_IRQTAB_H */
