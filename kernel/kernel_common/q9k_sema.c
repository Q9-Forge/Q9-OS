/*-------------------------------------------------------------------------------------------------
 * File:         q9k_sema.c
 *
 * Description:  Implementation of Q9-System semaphore state/count transitions and the portable
 *               Q9K_Sema helper (see q9k_sema.h). Plain C89/C11.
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
#include "q9k_sema.h"
#endif

#define Q9K_SEMA_COUNT_MAX ((uint32_t)0xFFFFFFFFU)

Q9K_API uint32_t q9k_sema_qlen_inc(uint32_t length)
{
    return (length < Q9K_SEMA_COUNT_MAX) ? (length + 1U) : Q9K_SEMA_COUNT_MAX;
}

Q9K_API uint32_t q9k_sema_qlen_dec(uint32_t length)
{
    return (length > 0U) ? (length - 1U) : 0U;
}

Q9K_API int q9k_sema_try_acquire(uint32_t *value, uint32_t *use_count)
{
    if (value == NULL || use_count == NULL) {
        return Q9K_FALSE;
    }
    if (*value != 0U) {
        return Q9K_FALSE;
    }
    *value = 1U;
    *use_count = q9k_sema_qlen_inc(*use_count);
    return Q9K_TRUE;
}

Q9K_API int q9k_sema_acquire_step(uint32_t *value, uint32_t *use_count, int counting)
{
    if (value == NULL || (counting && use_count == NULL)) {
        return Q9K_FALSE;
    }
    if (counting) {
        *use_count = q9k_sema_qlen_inc(*use_count);
    }
    if (*value == 0U) {
        if (counting) {
            *value = 1U;
        }
        return Q9K_TRUE;
    }
    return Q9K_FALSE;
}

Q9K_API int q9k_sema_release_step(uint32_t *value, uint32_t *use_count,
                                  int counting, int has_waiter)
{
    int ok = Q9K_TRUE;

    if (value == NULL || use_count == NULL) {
        return Q9K_FALSE;
    }
    if (counting) {
        *value = has_waiter ? 1U : 0U;
        if (*use_count == 0U) {
            ok = Q9K_FALSE;
        } else {
            --(*use_count);
        }
    } else if (*use_count == Q9K_SEMA_COUNT_MAX) {
        *use_count = 0U;
        ok = Q9K_FALSE;
    }
    return ok;
}

Q9K_API void q9k_sema_abort_wait(uint32_t *use_count, int counting)
{
    if (counting && use_count != NULL && *use_count > 0U) {
        --(*use_count);
    }
}

Q9K_API void q9k_sema_init(Q9K_Sema *sema)
{
    if (sema == NULL) {
        return;
    }
    sema->value = 0U;
    sema->use_count = 0U;
    sema->queue_length = 0U;
    q9k_qlink_init(&sema->waiters);
}

Q9K_API int q9k_sema_try_lock(Q9K_Sema *sema)
{
    if (sema == NULL) {
        return Q9K_FALSE;
    }
    return q9k_sema_try_acquire(&sema->value, &sema->use_count);
}

Q9K_API int q9k_sema_lock_or_enqueue(Q9K_Sema *sema, Q9K_QLink *waiter)
{
    if (sema == NULL) {
        return Q9K_FALSE;
    }
    if (q9k_sema_acquire_step(&sema->value, &sema->use_count, 1)) {
        return Q9K_TRUE;
    }
    if (waiter != NULL) {
        q9k_qlink_push_tail(&sema->waiters, waiter);
        sema->queue_length = q9k_sema_qlen_inc(sema->queue_length);
    }
    return Q9K_FALSE;
}

Q9K_API int q9k_sema_unlock(Q9K_Sema *sema, Q9K_QLink **out_woken)
{
    Q9K_QLink *woken = NULL;
    int has_waiter = 0;

    if (out_woken != NULL) {
        *out_woken = NULL;
    }
    if (sema == NULL) {
        return Q9K_FALSE;
    }
    if (!q9k_qlink_empty(&sema->waiters)) {
        woken = sema->waiters.next;
        q9k_qlink_remove(woken);
        sema->queue_length = q9k_sema_qlen_dec(sema->queue_length);
        has_waiter = 1;
    }
    if (out_woken != NULL) {
        *out_woken = woken;
    }
    return q9k_sema_release_step(&sema->value, &sema->use_count, 1, has_waiter);
}

Q9K_API void q9k_sema_cancel_waiter(Q9K_Sema *sema, Q9K_QLink *waiter)
{
    if (sema == NULL || waiter == NULL) {
        return;
    }
    if (!q9k_qlink_empty(waiter)) {
        q9k_qlink_remove(waiter);
        sema->queue_length = q9k_sema_qlen_dec(sema->queue_length);
        q9k_sema_abort_wait(&sema->use_count, 1);
    }
}
