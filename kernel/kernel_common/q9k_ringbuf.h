/*-------------------------------------------------------------------------------------------------
 * File:         q9k_ringbuf.h
 *
 * Description:  Record-oriented ring buffer shared across Q9-OS kernels: variable-length records
 *               with a 1-byte length field at offset Q9K_RINGBUF_LENOFF (never partial records),
 *               overwrite or halt mode when full, optional lost-record marker formatter and
 *               running counters of written and lost records. Caller owns the buffer memory.
 *               Supports both external and header-only linkage (see q9k_base.h).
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

#ifndef Q9K_RINGBUF_H
#define Q9K_RINGBUF_H

#include "q9k_base.h"

#define Q9K_RB_MODE_OVERWRITE    0U  /* full: oldest records are dropped, read head advances */
#define Q9K_RB_MODE_HALT         1U  /* full: new records are dropped, oldest data is kept */

#define Q9K_RINGBUF_LENOFF       1U  /* byte offset of the record length inside each record */
#define Q9K_RINGBUF_LOSTMARKER_MAX 24U /* max bytes formatted by a lost-record marker */
#define Q9K_RINGBUF_NAME_MAX     16U /* display name buffer size including NUL */

/* Formats a marker record for lost_count dropped records into out (at least
 * Q9K_RINGBUF_LOSTMARKER_MAX bytes) and returns its length. The length must be constant
 * independent of lost_count. */
typedef uint32_t (*Q9K_RingBufLostFmt)(uint8_t *out, uint32_t lost_count, void *ctx);

/* Ring buffer control block. */
typedef struct Q9K_RingBuf {
    uint8_t *data;                   /* caller-provided buffer */
    uint32_t size;                   /* buffer capacity in bytes */
    uint32_t write_off;              /* next write offset, 0..size-1 */
    uint32_t read_off;               /* oldest readable offset, 0..size-1 */
    uint32_t used;                   /* bytes currently in use */
    uint32_t written_count;          /* total real records written */
    uint32_t lost_count;             /* total records overwritten or dropped */
    Q9K_RingBufLostFmt lost_fmt;     /* optional marker formatter, NULL = counter only */
    void *lost_ctx;                  /* opaque context passed to lost_fmt */
    uint8_t mode;                    /* Q9K_RB_MODE_OVERWRITE or Q9K_RB_MODE_HALT */
    uint8_t id;                      /* caller-chosen buffer ID */
    char name[Q9K_RINGBUF_NAME_MAX]; /* display name, NUL-terminated */
} Q9K_RingBuf;

Q9K_API void q9k_ringbuf_init(Q9K_RingBuf *rb, uint8_t *data, uint32_t size,
                              uint8_t id, const char *name, uint8_t mode);
Q9K_API void q9k_ringbuf_set_lost_formatter(Q9K_RingBuf *rb,
                                            Q9K_RingBufLostFmt fmt,
                                            void *ctx);
Q9K_API int q9k_ringbuf_write(Q9K_RingBuf *rb, const uint8_t *rec, uint32_t rec_len);
Q9K_API uint32_t q9k_ringbuf_read(Q9K_RingBuf *rb, uint8_t *dst, uint32_t max_bytes,
                                  uint32_t *lost_out);
Q9K_API void q9k_ringbuf_clear(Q9K_RingBuf *rb);
Q9K_API uint32_t q9k_ringbuf_used(const Q9K_RingBuf *rb);
Q9K_API uint32_t q9k_ringbuf_free(const Q9K_RingBuf *rb);
Q9K_API uint32_t q9k_ringbuf_capacity(const Q9K_RingBuf *rb);

#ifdef Q9K_HEADER_ONLY
#include "q9k_ringbuf.c"
#endif

#endif /* Q9K_RINGBUF_H */
