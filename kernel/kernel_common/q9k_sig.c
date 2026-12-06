/*-------------------------------------------------------------------------------------------------
 * File:         q9k_sig.c
 *
 * Description:  Implementation of Q9-System signal classification, mask-level arithmetic and
 *               portable FIFO ring buffer (see q9k_sig.h). Plain C89/C11.
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_HEADER_ONLY
#include "q9k_sig.h"
#endif

Q9K_API int q9k_sig_is_kill(uint16_t sig)
{
    return (sig == Q9K_SIG_KILL) ? Q9K_TRUE : Q9K_FALSE;
}

Q9K_API int q9k_sig_is_wakeup(uint16_t sig)
{
    return (sig == Q9K_SIG_WAKE) ? Q9K_TRUE : Q9K_FALSE;
}

Q9K_API int q9k_sig_is_system(uint16_t sig)
{
    return (sig <= Q9K_SIG_SYSTEM_LAST) ? Q9K_TRUE : Q9K_FALSE;
}

Q9K_API int q9k_sig_is_maskable(uint16_t sig)
{
    return (sig != Q9K_SIG_KILL && sig != Q9K_SIG_WAKE) ? Q9K_TRUE : Q9K_FALSE;
}

Q9K_API uint16_t q9k_sig_mask_step(uint16_t level, int32_t mode)
{
    if (mode == 0) {
        return 0U;
    }
    if (mode > 0) {
        return (level < (uint16_t)0xFFFFU) ? (uint16_t)(level + 1U) : (uint16_t)0xFFFFU;
    }
    return (level > 0U) ? (uint16_t)(level - 1U) : 0U;
}

Q9K_API int q9k_sig_can_enqueue(uint32_t count, uint32_t capacity,
                                uint16_t sig, int has_pending_system)
{
    if (capacity == 0U || count >= capacity) {
        return Q9K_FALSE;
    }
    if (!q9k_sig_is_system(sig) && count == capacity - 1U && !has_pending_system) {
        return Q9K_FALSE;
    }
    return Q9K_TRUE;
}

Q9K_PRIVATE uint32_t q9k_sigq_slot_index(const Q9K_SigQueue *q, uint32_t offset)
{
    uint32_t idx = q->head + offset;

    if (idx >= q->capacity) {
        idx -= q->capacity;
    }
    return idx;
}

Q9K_API void q9k_sigq_init(Q9K_SigQueue *q, uint16_t *slots, uint32_t capacity)
{
    if (q == NULL) {
        return;
    }
    q->slots = (capacity != 0U) ? slots : NULL;
    q->capacity = (slots != NULL) ? capacity : 0U;
    q->head = 0U;
    q->count = 0U;
}

Q9K_API void q9k_sigq_clear(Q9K_SigQueue *q)
{
    if (q == NULL) {
        return;
    }
    q->head = 0U;
    q->count = 0U;
}

Q9K_API uint32_t q9k_sigq_count(const Q9K_SigQueue *q)
{
    return (q != NULL) ? q->count : 0U;
}

Q9K_API int q9k_sigq_empty(const Q9K_SigQueue *q)
{
    return (q == NULL || q->count == 0U) ? Q9K_TRUE : Q9K_FALSE;
}

Q9K_API int q9k_sigq_full(const Q9K_SigQueue *q)
{
    return (q == NULL || q->capacity == 0U || q->count >= q->capacity)
        ? Q9K_TRUE : Q9K_FALSE;
}

Q9K_API int q9k_sigq_has_system(const Q9K_SigQueue *q, uint16_t *out_sig)
{
    uint32_t i;

    if (q == NULL || q->slots == NULL || q->capacity == 0U) {
        return Q9K_FALSE;
    }
    for (i = 0U; i < q->count; ++i) {
        uint16_t s = q->slots[q9k_sigq_slot_index(q, i)];

        if (q9k_sig_is_system(s)) {
            if (out_sig != NULL) {
                *out_sig = s;
            }
            return Q9K_TRUE;
        }
    }
    return Q9K_FALSE;
}

Q9K_API int q9k_sigq_push(Q9K_SigQueue *q, uint16_t sig)
{
    uint32_t idx;

    if (q == NULL || q->slots == NULL || q->capacity == 0U || q->count >= q->capacity) {
        return Q9K_FALSE;
    }
    idx = q9k_sigq_slot_index(q, q->count);
    q->slots[idx] = sig;
    ++q->count;
    return Q9K_TRUE;
}

Q9K_API int q9k_sigq_push_os9(Q9K_SigQueue *q, uint16_t sig)
{
    if (q == NULL || q->slots == NULL) {
        return Q9K_FALSE;
    }
    if (!q9k_sig_can_enqueue(q->count, q->capacity, sig, q9k_sigq_has_system(q, NULL))) {
        return Q9K_FALSE;
    }
    return q9k_sigq_push(q, sig);
}

Q9K_API int q9k_sigq_peek(const Q9K_SigQueue *q, uint16_t *out_sig)
{
    if (q == NULL || q->slots == NULL || q->count == 0U) {
        return Q9K_FALSE;
    }
    if (out_sig != NULL) {
        *out_sig = q->slots[q->head];
    }
    return Q9K_TRUE;
}

Q9K_API int q9k_sigq_pop(Q9K_SigQueue *q, uint16_t *out_sig)
{
    if (q == NULL || q->slots == NULL || q->count == 0U) {
        return Q9K_FALSE;
    }
    if (out_sig != NULL) {
        *out_sig = q->slots[q->head];
    }
    ++q->head;
    if (q->head >= q->capacity) {
        q->head = 0U;
    }
    --q->count;
    return Q9K_TRUE;
}

Q9K_API int q9k_sigq_pop_deliverable(Q9K_SigQueue *q, uint16_t mask_level,
                                     uint16_t *out_sig)
{
    uint32_t i;

    if (q == NULL || q->slots == NULL || q->count == 0U) {
        return Q9K_FALSE;
    }
    if (mask_level == 0U) {
        return q9k_sigq_pop(q, out_sig);
    }
    for (i = 0U; i < q->count; ++i) {
        uint16_t s = q->slots[q9k_sigq_slot_index(q, i)];

        if (!q9k_sig_is_maskable(s)) {
            uint32_t k;

            if (out_sig != NULL) {
                *out_sig = s;
            }
            for (k = i; k + 1U < q->count; ++k) {
                q->slots[q9k_sigq_slot_index(q, k)] =
                    q->slots[q9k_sigq_slot_index(q, k + 1U)];
            }
            --q->count;
            return Q9K_TRUE;
        }
    }
    return Q9K_FALSE;
}

Q9K_API uint32_t q9k_sigq_remove_matching(Q9K_SigQueue *q, uint16_t sig)
{
    uint32_t read_off;
    uint32_t write_off = 0U;
    uint32_t removed = 0U;

    if (q == NULL || q->slots == NULL || q->count == 0U) {
        return 0U;
    }
    for (read_off = 0U; read_off < q->count; ++read_off) {
        uint16_t s = q->slots[q9k_sigq_slot_index(q, read_off)];

        if (s == sig) {
            ++removed;
        } else {
            if (write_off != read_off) {
                q->slots[q9k_sigq_slot_index(q, write_off)] = s;
            }
            ++write_off;
        }
    }
    q->count = write_off;
    return removed;
}
