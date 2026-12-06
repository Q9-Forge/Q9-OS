/*-------------------------------------------------------------------------------------------------
 * File:         q9k_sig.h
 *
 * Description:  Portable Q9-System signal classification, mask-level arithmetic and FIFO ring
 *               buffer (Q9K_SigQueue), shared by the 68k, x86 and ARM64 kernels. Plain C89/C11,
 *               supports external and header-only linkage (see q9k_base.h).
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

#ifndef Q9K_SIG_H
#define Q9K_SIG_H

#include "q9k_base.h"

/* Classic Q9-System signal codes. */
#define Q9K_SIG_KILL        0U     /* unconditional process termination (non-maskable) */
#define Q9K_SIG_WAKE        1U     /* wake a sleeping process (not delivered to intercept) */
#define Q9K_SIG_ABORT       2U     /* keyboard abort */
#define Q9K_SIG_INTERRUPT   3U     /* keyboard interrupt */
#define Q9K_SIG_SYSTEM_LAST 31U    /* 0..31 are system/deadly signals; >= 32 are user signals */

/* Caller-owned FIFO ring buffer for queued 16-bit Q9-System signal codes. */
typedef struct q9k_sig_queue {
    uint16_t *slots;
    uint32_t capacity;
    uint32_t head;
    uint32_t count;
} Q9K_SigQueue;

/* Signal classification helpers. */
Q9K_API int q9k_sig_is_kill(uint16_t sig);
Q9K_API int q9k_sig_is_wakeup(uint16_t sig);
Q9K_API int q9k_sig_is_system(uint16_t sig);
Q9K_API int q9k_sig_is_maskable(uint16_t sig);

/* Q$SigMask level update: mode == 0 clears to 0, mode > 0 increments (saturating at 0xFFFF),
 * mode < 0 decrements (clamped at 0). */
Q9K_API uint16_t q9k_sig_mask_step(uint16_t level, int32_t mode);

/* OS-9 queue admission check: reserves the last free slot for a system signal (<= 31) unless one
 * is already pending in the queue. */
Q9K_API int q9k_sig_can_enqueue(uint32_t count, uint32_t capacity,
                                uint16_t sig, int has_pending_system);

/* Generic FIFO signal ring buffer operations (NULL- and capacity-0-safe). */
Q9K_API void     q9k_sigq_init(Q9K_SigQueue *q, uint16_t *slots, uint32_t capacity);
Q9K_API void     q9k_sigq_clear(Q9K_SigQueue *q);
Q9K_API uint32_t q9k_sigq_count(const Q9K_SigQueue *q);
Q9K_API int      q9k_sigq_empty(const Q9K_SigQueue *q);
Q9K_API int      q9k_sigq_full(const Q9K_SigQueue *q);
Q9K_API int      q9k_sigq_has_system(const Q9K_SigQueue *q, uint16_t *out_sig);
Q9K_API int      q9k_sigq_push(Q9K_SigQueue *q, uint16_t sig);
Q9K_API int      q9k_sigq_push_os9(Q9K_SigQueue *q, uint16_t sig);
Q9K_API int      q9k_sigq_peek(const Q9K_SigQueue *q, uint16_t *out_sig);
Q9K_API int      q9k_sigq_pop(Q9K_SigQueue *q, uint16_t *out_sig);
Q9K_API int      q9k_sigq_pop_deliverable(Q9K_SigQueue *q, uint16_t mask_level,
                                          uint16_t *out_sig);
Q9K_API uint32_t q9k_sigq_remove_matching(Q9K_SigQueue *q, uint16_t sig);

#ifdef Q9K_HEADER_ONLY
#include "q9k_sig.c"
#endif

#endif /* Q9K_SIG_H */
