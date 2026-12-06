/*-------------------------------------------------------------------------------------------------
 * File:         q9k_sched.c
 *
 * Description:  Implementation of Q9-System scheduler priority/aging policy and circular intrusive
 *               doubly linked queue primitives (see q9k_sched.h). Plain C89/C11.
 * Owner:        afoe / gud
 * Version:      0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 * 26-12-06| 0.11| Add q9k_sched_age_capped for step-by-one capped aging (x86 semantics)    | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_HEADER_ONLY
#include "q9k_sched.h"
#endif

Q9K_API int q9k_sched_eligible(uint16_t priority, uint16_t age, uint16_t minimum)
{
    return (priority >= minimum && age >= minimum) ? Q9K_TRUE : Q9K_FALSE;
}

Q9K_API uint16_t q9k_sched_age_step(uint16_t priority, uint16_t age,
                                    uint16_t minimum, uint16_t maximum)
{
    uint16_t limit;

    if (!q9k_sched_eligible(priority, age, minimum)) {
        return age;
    }
    if (maximum != 0U && priority > maximum) {
        return priority;
    }
    limit = (maximum != 0U) ? maximum : (uint16_t)0xFFFFU;
    return (age < limit) ? (uint16_t)(age + 1U) : limit;
}

Q9K_API uint16_t q9k_sched_age_capped(uint16_t age, uint16_t maximum)
{
    uint16_t limit = (maximum != 0U) ? maximum : (uint16_t)0xFFFFU;

    return (age < limit) ? (uint16_t)(age + 1U) : age;
}

Q9K_API void q9k_qlink_init(Q9K_QLink *link)
{
    if (link == NULL) {
        return;
    }
    link->next = link;
    link->prev = link;
}

Q9K_API int q9k_qlink_empty(const Q9K_QLink *queue)
{
    if (queue == NULL) {
        return Q9K_TRUE;
    }
    return (queue->next == queue) ? Q9K_TRUE : Q9K_FALSE;
}

Q9K_API void q9k_qlink_remove(Q9K_QLink *node)
{
    if (node == NULL) {
        return;
    }
    node->prev->next = node->next;
    node->next->prev = node->prev;
    q9k_qlink_init(node);
}

Q9K_API void q9k_qlink_insert_before(Q9K_QLink *position, Q9K_QLink *node)
{
    if (position == NULL || node == NULL) {
        return;
    }
    node->prev = position->prev;
    node->next = position;
    position->prev->next = node;
    position->prev = node;
}

Q9K_API void q9k_qlink_push_tail(Q9K_QLink *queue, Q9K_QLink *node)
{
    q9k_qlink_insert_before(queue, node);
}
