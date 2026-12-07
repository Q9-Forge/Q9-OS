/*-------------------------------------------------------------------------------------------------
 * File:         q9k_irqtab.c
 *
 * Description:  Implementation of the target-independent, priority-ordered interrupt polling
 *               table (Q$Irq semantics) declared in q9k_irqtab.h. Compiled either as its own
 *               translation unit (external linkage) or included by q9k_irqtab.h under
 *               Q9K_HEADER_ONLY.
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

#ifndef Q9K_HEADER_ONLY
#include "q9k_irqtab.h"
#endif

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_irqtab_first_for_vec
 * Description:  Finds the first array index holding an entry for vector, or the insertion index
 *               where vector's range begins when no entry for vector is installed.
 * Parameter:    const Q9K_IrqTable *tab          interrupt polling table (non-NULL)
 *               uint32_t vector                  interrupt vector number
 * Return:       uint32_t                         first index with entries[i].vector >= vector
 *-------------------------------------------------------------------------------------------------*/
Q9K_PRIVATE uint32_t q9k_irqtab_first_for_vec(const Q9K_IrqTable *tab, uint32_t vector)
{
    uint32_t i;

    for (i = 0U; i < tab->count; ++i) {
        if (tab->entries[i].vector >= vector) {
            return i;
        }
    }
    return tab->count;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_irqtab_init
 * Description:  Initializes an interrupt polling table with caller-supplied backing storage.
 * Parameter:    Q9K_IrqTable *tab                table to initialize
 *               Q9K_IrqEntry *entries            backing array of at least capacity elements
 *               uint32_t capacity                maximum number of entries
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_PARAM
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_irqtab_init(Q9K_IrqTable *tab, Q9K_IrqEntry *entries, uint32_t capacity)
{
    if (tab == NULL) {
        return Q9K_ERR_PARAM;
    }
    if (capacity > 0U && entries == NULL) {
        return Q9K_ERR_PARAM;
    }
    tab->entries = entries;
    tab->capacity = capacity;
    tab->count = 0U;
    return Q9K_ERR_OK;
}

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
Q9K_API uint32_t q9k_irqtab_add(Q9K_IrqTable *tab, const Q9K_IrqEntry *entry)
{
    uint32_t start;
    uint32_t pos;
    uint32_t i;

    if (tab == NULL || entry == NULL || entry->service == (uintptr_t)0U) {
        return Q9K_ERR_PARAM;
    }
    if (tab->entries == NULL || tab->count >= tab->capacity) {
        return Q9K_ERR_MEMFUL;
    }

    start = q9k_irqtab_first_for_vec(tab, entry->vector);

    /* Enforce Q$Irq priority conflict rules among existing entries on this vector. */
    if (entry->priority != Q9K_IRQ_PRIO_LAST) {
        for (i = start; i < tab->count && tab->entries[i].vector == entry->vector; ++i) {
            uint16_t existing = tab->entries[i].priority;

            if (existing == Q9K_IRQ_PRIO_LAST) {
                continue;
            }
            if (existing == Q9K_IRQ_PRIO_EXCLUSIVE) {
                return Q9K_ERR_VCTBSY;
            }
            if (entry->priority == Q9K_IRQ_PRIO_EXCLUSIVE) {
                return Q9K_ERR_VCTBSY;
            }
            if (existing == Q9K_IRQ_PRIO_HIGH && entry->priority == Q9K_IRQ_PRIO_HIGH) {
                return Q9K_ERR_VCTBSY;
            }
        }
    }

    /* Stable insertion point: behind all entries of the same vector with priority <= new. */
    pos = start;
    while (pos < tab->count &&
           tab->entries[pos].vector == entry->vector &&
           tab->entries[pos].priority <= entry->priority) {
        ++pos;
    }

    for (i = tab->count; i > pos; --i) {
        tab->entries[i] = tab->entries[i - 1U];
    }
    tab->entries[pos] = *entry;
    tab->count += 1U;
    return Q9K_ERR_OK;
}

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
                                   uintptr_t service, uintptr_t data)
{
    uint32_t start;
    uint32_t i;

    if (tab == NULL || tab->entries == NULL) {
        return Q9K_ERR_PARAM;
    }

    start = q9k_irqtab_first_for_vec(tab, vector);
    for (i = start; i < tab->count && tab->entries[i].vector == vector; ++i) {
        if (tab->entries[i].data != data) {
            continue;
        }
        if (service != (uintptr_t)0U && tab->entries[i].service != service) {
            continue;
        }
        while (i + 1U < tab->count) {
            tab->entries[i] = tab->entries[i + 1U];
            ++i;
        }
        tab->count -= 1U;
        return Q9K_ERR_OK;
    }
    return Q9K_ERR_PARAM;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_irqtab_count
 * Description:  Counts the number of entries currently installed for a vector.
 * Parameter:    const Q9K_IrqTable *tab          interrupt polling table (NULL returns 0)
 *               uint32_t vector                  interrupt vector number
 * Return:       uint32_t                         number of matching entries
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_irqtab_count(const Q9K_IrqTable *tab, uint32_t vector)
{
    uint32_t start;
    uint32_t i;
    uint32_t n = 0U;

    if (tab == NULL || tab->entries == NULL) {
        return 0U;
    }
    start = q9k_irqtab_first_for_vec(tab, vector);
    for (i = start; i < tab->count && tab->entries[i].vector == vector; ++i) {
        ++n;
    }
    return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_irqtab_find
 * Description:  Returns the index-th (0-based, priority-ordered) entry installed for a vector.
 * Parameter:    const Q9K_IrqTable *tab          interrupt polling table
 *               uint32_t vector                  interrupt vector number
 *               uint32_t index                   0-based position within the vector's handlers
 * Return:       const Q9K_IrqEntry *             matching entry pointer, or NULL if not found
 *-------------------------------------------------------------------------------------------------*/
Q9K_API const Q9K_IrqEntry *q9k_irqtab_find(const Q9K_IrqTable *tab,
                                            uint32_t vector, uint32_t index)
{
    uint32_t start;
    uint32_t pos;

    if (tab == NULL || tab->entries == NULL) {
        return NULL;
    }
    start = q9k_irqtab_first_for_vec(tab, vector);
    if (index >= tab->count - start) {
        return NULL;
    }
    pos = start + index;
    if (tab->entries[pos].vector != vector) {
        return NULL;
    }
    return &tab->entries[pos];
}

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
                                Q9K_IrqDispatchFn fn, void *ctx)
{
    uint32_t start;
    uint32_t i;
    int called = 0;

    if (tab == NULL || tab->entries == NULL || fn == NULL) {
        return Q9K_IRQ_NONE;
    }

    start = q9k_irqtab_first_for_vec(tab, vector);
    for (i = start; i < tab->count && tab->entries[i].vector == vector; ++i) {
        if (tab->entries[i].service == (uintptr_t)0U) {
            continue;
        }
        called = 1;
        if (fn(&tab->entries[i], ctx) != 0) {
            return Q9K_IRQ_HANDLED;
        }
    }
    return called ? Q9K_IRQ_UNCLAIMED : Q9K_IRQ_NONE;
}
