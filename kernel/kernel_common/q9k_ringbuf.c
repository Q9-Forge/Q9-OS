/*-------------------------------------------------------------------------------------------------
 * File:         q9k_ringbuf.c
 *
 * Description:  Record-oriented ring buffer implementation (see q9k_ringbuf.h). Compiled once
 *               per program, or pulled in by the header in header-only mode (Q9K_HEADER_ONLY).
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

#include "q9k_ringbuf.h"

#ifndef Q9K_RINGBUF_C
#define Q9K_RINGBUF_C

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_rb_rec_len_at
 * Description:  Reads the length byte of the record starting at circular offset off.
 * Parameter:    const Q9K_RingBuf *rb            ring buffer
 *               uint32_t off                     record start offset (< rb->size)
 * Return:       uint32_t                         record length in bytes
 *-------------------------------------------------------------------------------------------------
 */
Q9K_PRIVATE uint32_t q9k_rb_rec_len_at(const Q9K_RingBuf *rb, uint32_t off)
{
    uint32_t len_off;

    if (rb->size <= Q9K_RINGBUF_LENOFF)
        return 0U;
    len_off = (off < rb->size - Q9K_RINGBUF_LENOFF)
        ? (off + Q9K_RINGBUF_LENOFF)
        : (off - (rb->size - Q9K_RINGBUF_LENOFF));
    return (uint32_t)rb->data[len_off];
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_rb_copy_in
 * Description:  Copies len bytes from src into the circular buffer starting at off.
 * Parameter:    Q9K_RingBuf *rb                  ring buffer
 *               uint32_t off                     start offset (< rb->size)
 *               const uint8_t *src               source bytes
 *               uint32_t len                     number of bytes (<= rb->size)
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
Q9K_PRIVATE void q9k_rb_copy_in(Q9K_RingBuf *rb, uint32_t off,
                                const uint8_t *src, uint32_t len)
{
    uint32_t i;

    for (i = 0U; i < len; ++i) {
        uint32_t at = (i < rb->size - off) ? (off + i) : (i - (rb->size - off));
        rb->data[at] = src[i];
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_ringbuf_init
 * Description:  Initializes a ring buffer on caller-owned memory.
 * Parameter:    Q9K_RingBuf *rb                  control block
 *               uint8_t *data                    buffer memory
 *               uint32_t size                    buffer size in bytes
 *               uint8_t id                       buffer number
 *               const char *name                 display name (NULL -> "")
 *               uint8_t mode                     Q9K_RB_MODE_OVERWRITE or Q9K_RB_MODE_HALT
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API void q9k_ringbuf_init(Q9K_RingBuf *rb, uint8_t *data, uint32_t size,
                              uint8_t id, const char *name, uint8_t mode)
{
    uint32_t i = 0U;

    if (rb == NULL)
        return;
    rb->data = data;
    rb->size = (data != NULL) ? size : 0U;
    rb->write_off = 0U;
    rb->read_off = 0U;
    rb->used = 0U;
    rb->written_count = 0U;
    rb->lost_count = 0U;
    rb->lost_fmt = NULL;
    rb->lost_ctx = NULL;
    rb->mode = mode;
    rb->id = id;

    if (name != NULL) {
        while (i + 1U < Q9K_RINGBUF_NAME_MAX && name[i] != '\0') {
            rb->name[i] = name[i];
            ++i;
        }
    }
    rb->name[i] = '\0';
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_ringbuf_set_lost_formatter
 * Description:  Registers an optional lost-record marker formatter.
 * Parameter:    Q9K_RingBuf *rb                  control block
 *               Q9K_RingBufLostFmt fmt           formatter callback (NULL disables markers)
 *               void *ctx                        opaque context passed to fmt
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API void q9k_ringbuf_set_lost_formatter(Q9K_RingBuf *rb,
                                            Q9K_RingBufLostFmt fmt,
                                            void *ctx)
{
    if (rb == NULL)
        return;
    rb->lost_fmt = fmt;
    rb->lost_ctx = ctx;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_ringbuf_write
 * Description:  Writes one complete record into the ring buffer. In overwrite mode oldest
 *               records are dropped until the new record (plus an optional lost marker) fits.
 * Parameter:    Q9K_RingBuf *rb                  control block
 *               const uint8_t *rec               record bytes (with length coded at LENOFF)
 *               uint32_t rec_len                 full record length in bytes
 * Return:       int                              Q9K_TRUE if written, Q9K_FALSE if dropped or
 *                                                invalid arguments
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_ringbuf_write(Q9K_RingBuf *rb, const uint8_t *rec, uint32_t rec_len)
{
    uint32_t free_bytes;
    uint32_t lost_this_op = 0U;
    uint32_t marker_len = 0U;
    uint8_t marker_buf[Q9K_RINGBUF_LOSTMARKER_MAX];

    if (rb == NULL || rb->data == NULL || rec == NULL ||
        rec_len == 0U || rec_len > rb->size || rb->used > rb->size)
        return Q9K_FALSE;

    free_bytes = rb->size - rb->used;

    if (rec_len > free_bytes) {
        if (rb->mode == Q9K_RB_MODE_HALT) {
            ++rb->lost_count;
            return Q9K_FALSE;
        }
        if (rb->lost_fmt != NULL) {
            marker_len = rb->lost_fmt(marker_buf, 0U, rb->lost_ctx);
            if (marker_len > Q9K_RINGBUF_LOSTMARKER_MAX ||
                marker_len > rb->size - rec_len)
                marker_len = 0U;
        }

        while (rec_len + marker_len > free_bytes) {
            uint32_t old_len = q9k_rb_rec_len_at(rb, rb->read_off);

            if (old_len == 0U || old_len > rb->used) {
                rb->read_off = rb->write_off;
                rb->used = 0U;
                free_bytes = rb->size;
                break;
            }
            rb->read_off = (old_len < rb->size - rb->read_off)
                ? (rb->read_off + old_len)
                : (old_len - (rb->size - rb->read_off));
            rb->used -= old_len;
            free_bytes += old_len;
            ++rb->lost_count;
            ++lost_this_op;
        }

        if (lost_this_op > 0U && rb->lost_fmt != NULL && marker_len > 0U) {
            uint32_t final_len = rb->lost_fmt(marker_buf, lost_this_op, rb->lost_ctx);

            if (final_len > 0U && final_len <= marker_len) {
                uint32_t marker_pos = (rb->read_off >= final_len)
                    ? (rb->read_off - final_len)
                    : (rb->size - (final_len - rb->read_off));

                q9k_rb_copy_in(rb, marker_pos, marker_buf, final_len);
                rb->read_off = marker_pos;
                rb->used += final_len;
            }
        }
    }

    q9k_rb_copy_in(rb, rb->write_off, rec, rec_len);
    rb->write_off = (rec_len < rb->size - rb->write_off)
        ? (rb->write_off + rec_len)
        : (rec_len - (rb->size - rb->write_off));
    rb->used += rec_len;
    ++rb->written_count;
    return Q9K_TRUE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_ringbuf_read
 * Description:  Copies whole records from the read head into dst (up to max_bytes) and advances
 *               the read head by those records.
 * Parameter:    Q9K_RingBuf *rb                  control block
 *               uint8_t *dst                     target buffer
 *               uint32_t max_bytes               target buffer capacity in bytes
 *               uint32_t *lost_out               optional: receives total lost_count
 * Return:       uint32_t                         number of bytes copied
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_ringbuf_read(Q9K_RingBuf *rb, uint8_t *dst, uint32_t max_bytes,
                                  uint32_t *lost_out)
{
    uint32_t copied = 0U;
    uint32_t off;
    uint32_t remaining;

    if (rb == NULL)
        return 0U;
    if (lost_out != NULL)
        *lost_out = rb->lost_count;
    if (rb->data == NULL || dst == NULL || max_bytes == 0U || rb->used > rb->size)
        return 0U;

    off = rb->read_off;
    remaining = rb->used;

    while (remaining > 0U) {
        uint32_t rec_len = q9k_rb_rec_len_at(rb, off);
        uint32_t i;

        if (rec_len == 0U || rec_len > remaining)
            break;
        if (rec_len > max_bytes - copied)
            break;

        for (i = 0U; i < rec_len; ++i) {
            uint32_t src = (i < rb->size - off) ? (off + i) : (i - (rb->size - off));
            dst[copied + i] = rb->data[src];
        }
        copied += rec_len;
        off = (rec_len < rb->size - off)
            ? (off + rec_len)
            : (rec_len - (rb->size - off));
        remaining -= rec_len;
    }

    rb->read_off = off;
    rb->used = remaining;
    return copied;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_ringbuf_clear
 * Description:  Drops all buffered records while keeping the running written/lost counters.
 * Parameter:    Q9K_RingBuf *rb                  control block
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API void q9k_ringbuf_clear(Q9K_RingBuf *rb)
{
    if (rb == NULL)
        return;
    rb->write_off = 0U;
    rb->read_off = 0U;
    rb->used = 0U;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_ringbuf_used / q9k_ringbuf_free / q9k_ringbuf_capacity
 * Description:  Query current used bytes, free bytes and total capacity.
 * Parameter:    const Q9K_RingBuf *rb            control block
 * Return:       uint32_t                         byte count (0 if NULL)
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_ringbuf_used(const Q9K_RingBuf *rb)
{
    return (rb != NULL) ? rb->used : 0U;
}

Q9K_API uint32_t q9k_ringbuf_free(const Q9K_RingBuf *rb)
{
    if (rb == NULL || rb->used > rb->size)
        return 0U;
    return rb->size - rb->used;
}

Q9K_API uint32_t q9k_ringbuf_capacity(const Q9K_RingBuf *rb)
{
    return (rb != NULL) ? rb->size : 0U;
}

#endif /* Q9K_RINGBUF_C */
