/*-------------------------------------------------------------------------------------------------
 * File:         q9k_sched.h
 *
 * Description:  Portable Q9-System scheduler priority/aging policy and circular intrusive doubly
 *               linked queue (Q9K_QLink), shared by the 68k, x86 and ARM64 kernels. Plain
 *               C89/C11, supports external and header-only linkage (see q9k_base.h).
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

#ifndef Q9K_SCHED_H
#define Q9K_SCHED_H

#include "q9k_base.h"

/* Circular doubly linked intrusive queue link; an empty head or unqueued node points to itself. */
typedef struct q9k_qlink {
    struct q9k_qlink *next;
    struct q9k_qlink *prev;
} Q9K_QLink;

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_sched_eligible
 * Description:  Checks whether a process with the given priority and age meets the minimum
 *               runnable priority threshold.
 * Parameter:    uint16_t priority                process priority
 *               uint16_t age                     current scheduling age
 *               uint16_t minimum                 minimum priority threshold (0 = no limit)
 * Return:       int                              Q9K_TRUE if eligible, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_sched_eligible(uint16_t priority, uint16_t age, uint16_t minimum);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_sched_age_step
 * Description:  Computes the next scheduling age of a waiting process:
 *                 - if not eligible under minimum, age is unchanged;
 *                 - if maximum > 0 and priority > maximum, returns priority (high-priority
 *                   processes above the ceiling do not age);
 *                 - otherwise increments age by 1 up to limit = (maximum ? maximum : 0xFFFF).
 * Parameter:    uint16_t priority                process priority
 *               uint16_t age                     current scheduling age
 *               uint16_t minimum                 minimum priority threshold (0 = no limit)
 *               uint16_t maximum                 maximum aging cap (0 = UINT16_MAX)
 * Return:       uint16_t                         updated scheduling age
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint16_t q9k_sched_age_step(uint16_t priority, uint16_t age,
                                    uint16_t minimum, uint16_t maximum);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_sched_age_capped
 * Description:  Increments age by 1 if age < limit, where limit = (maximum != 0 ? maximum :
 *               0xFFFF). Leaves ages already at or above limit unchanged (exact x86
 *               Q9X_SchedActivate aging semantics).
 * Parameter:    uint16_t age                     current scheduling age
 *               uint16_t maximum                 maximum aging cap (0 = UINT16_MAX)
 * Return:       uint16_t                         updated scheduling age
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint16_t q9k_sched_age_capped(uint16_t age, uint16_t maximum);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_qlink_init
 * Description:  Initializes a queue head as empty or a node as unqueued (points to itself).
 * Parameter:    Q9K_QLink *link                  queue head or node (NULL is ignored)
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
Q9K_API void q9k_qlink_init(Q9K_QLink *link);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_qlink_empty
 * Description:  Reports whether a circular queue has no members (NULL is treated as empty).
 * Parameter:    const Q9K_QLink *queue           queue head
 * Return:       int                              Q9K_TRUE if empty, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_qlink_empty(const Q9K_QLink *queue);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_qlink_remove
 * Description:  Unlinks a node from its queue and resets it to point to itself.
 * Parameter:    Q9K_QLink *node                  node to unlink (NULL is ignored)
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
Q9K_API void q9k_qlink_remove(Q9K_QLink *node);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_qlink_insert_before
 * Description:  Inserts an unqueued node directly in front of position.
 * Parameter:    Q9K_QLink *position              anchor node or queue head
 *               Q9K_QLink *node                  node to insert
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
Q9K_API void q9k_qlink_insert_before(Q9K_QLink *position, Q9K_QLink *node);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_qlink_push_tail
 * Description:  Appends an unqueued node at the tail of queue (equivalent to insert_before head).
 * Parameter:    Q9K_QLink *queue                 queue head
 *               Q9K_QLink *node                  node to append
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
Q9K_API void q9k_qlink_push_tail(Q9K_QLink *queue, Q9K_QLink *node);

#ifdef Q9K_HEADER_ONLY
#include "q9k_sched.c"
#endif

#endif /* Q9K_SCHED_H */
