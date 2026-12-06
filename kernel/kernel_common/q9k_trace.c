/*-------------------------------------------------------------------------------------------------
 * File:         q9k_trace.c
 *
 * Description:  Implementation of the portable Q9-System service trace record format and filter
 *               logic (see q9k_trace.h). Pure C89/C11, uses q9k_endian for big-endian wire fields.
 * Owner:        afoe / isa
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version (extracted from kernel_68k/q9m68k_trace)                 | isa
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_HEADER_ONLY
#include "q9k_trace.h"
#endif

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_trace_put_header
 * Description:  Writes the 12-byte big-endian service trace record head into out.
 * Parameter:    uint8_t *out                     destination buffer (at least 12 bytes)
 *               uint8_t rec_type, rec_len        record type and total length
 *               uint8_t code, flags              callcode/function id and flag bits
 *               uint16_t pid, uint32_t tick, uint16_t fine_time   process id and timestamp
 * Return:       uint32_t                         header length (Q9K_TRACE_HDR_LEN)
 *-------------------------------------------------------------------------------------------------*/
static uint32_t q9k_trace_put_header(uint8_t *out, uint8_t rec_type, uint8_t rec_len,
                                     uint8_t code, uint8_t flags,
                                     uint16_t pid, uint32_t tick, uint16_t fine_time)
{
    out[0] = rec_type;
    out[1] = rec_len;
    out[2] = code;
    out[3] = flags;
    q9k_write_u16_be(out + 4, pid);
    q9k_write_u32_be(out + 6, tick);
    q9k_write_u16_be(out + 10, fine_time);
    return Q9K_TRACE_HDR_LEN;
}

Q9K_API void q9k_trace_filter_init(Q9K_TraceFilter *f)
{
    uint32_t i;

    if (f == NULL) {
        return;
    }
    for (i = 0U; i < Q9K_TRACE_MASK_BYTES; ++i) {
        f->syscall_mask[i] = 0xFFU;
        f->internal_mask[i] = 0x00U;
    }
    f->pid = 0U;
    f->user = 0U;
    f->path = (uint16_t)Q9K_TRACE_PATH_ANY;
    f->file_id = 0U;
    f->error_only = 0U;
    f->detail = 1U;
}

Q9K_API void q9k_trace_mask_set(uint8_t *mask, uint32_t code)
{
    if (mask == NULL || code >= Q9K_TRACE_MASK_BITS) {
        return;
    }
    mask[code >> 3] = (uint8_t)(mask[code >> 3] | (uint8_t)(1U << (code & 7U)));
}

Q9K_API void q9k_trace_mask_clear(uint8_t *mask, uint32_t code)
{
    if (mask == NULL || code >= Q9K_TRACE_MASK_BITS) {
        return;
    }
    mask[code >> 3] = (uint8_t)(mask[code >> 3] & (uint8_t)(~(1U << (code & 7U))));
}

Q9K_API int q9k_trace_mask_test(const uint8_t *mask, uint32_t code)
{
    if (mask == NULL || code >= Q9K_TRACE_MASK_BITS) {
        return Q9K_FALSE;
    }
    return ((mask[code >> 3] & (uint8_t)(1U << (code & 7U))) != 0U) ? Q9K_TRUE : Q9K_FALSE;
}

Q9K_API int q9k_trace_should_log(const Q9K_TraceFilter *f, const Q9K_TraceEvent *ev)
{
    int is_intern;

    if (f == NULL || ev == NULL) {
        return Q9K_FALSE;
    }

    is_intern = (ev->rec_type == Q9K_TRACE_REC_INTERN_ENTRY ||
                 ev->rec_type == Q9K_TRACE_REC_INTERN_RETURN);

    if (is_intern && f->detail < 3U) {
        return Q9K_FALSE;
    }

    if (is_intern) {
        if (!q9k_trace_mask_test(f->internal_mask, (uint32_t)ev->code)) {
            return Q9K_FALSE;
        }
    } else {
        if (!q9k_trace_mask_test(f->syscall_mask, (uint32_t)ev->code)) {
            return Q9K_FALSE;
        }
    }

    if (f->pid != 0U && f->pid != ev->pid) {
        return Q9K_FALSE;
    }

    if (f->user != 0U && f->user != ev->user) {
        return Q9K_FALSE;
    }

    if (f->path != (uint16_t)Q9K_TRACE_PATH_ANY &&
        ev->path != (uint16_t)Q9K_TRACE_PATH_ANY &&
        f->path != ev->path) {
        return Q9K_FALSE;
    }

    if (f->file_id != 0U && ev->file_id != 0U && f->file_id != ev->file_id) {
        return Q9K_FALSE;
    }

    if (f->error_only != 0U) {
        if ((ev->rec_type == Q9K_TRACE_REC_RETURN ||
             ev->rec_type == Q9K_TRACE_REC_INTERN_RETURN) &&
            ev->carry_set == 0) {
            return Q9K_FALSE;
        }
    }

    return Q9K_TRUE;
}

Q9K_API uint32_t q9k_trace_build_record(uint8_t *out, uint8_t rec_type, uint8_t code,
                                        uint32_t depth, int carry_set,
                                        uint16_t pid, uint32_t tick, uint16_t fine_time,
                                        const uint8_t *payload, uint32_t payload_len)
{
    uint8_t flags;
    uint32_t max_payload;
    uint32_t i;

    if (out == NULL) {
        return 0U;
    }
    if (payload == NULL && payload_len > 0U) {
        return 0U;
    }
    if (rec_type != Q9K_TRACE_REC_ENTRY &&
        rec_type != Q9K_TRACE_REC_RETURN &&
        rec_type != Q9K_TRACE_REC_INTERN_ENTRY &&
        rec_type != Q9K_TRACE_REC_INTERN_RETURN) {
        return 0U;
    }

    flags = (uint8_t)(depth & Q9K_TRACE_FLAG_DEPTH_MASK);
    if (carry_set != 0) {
        flags = (uint8_t)(flags | Q9K_TRACE_FLAG_CARRY);
    }

    max_payload = Q9K_TRACE_MAX_REC - Q9K_TRACE_HDR_LEN;
    if (payload_len > max_payload) {
        payload_len = max_payload;
        flags = (uint8_t)(flags | Q9K_TRACE_FLAG_TRUNC);
    }

    q9k_trace_put_header(out, rec_type, (uint8_t)(Q9K_TRACE_HDR_LEN + payload_len),
                         code, flags, pid, tick, fine_time);

    for (i = 0U; i < payload_len; ++i) {
        out[Q9K_TRACE_HDR_LEN + i] = payload[i];
    }

    return Q9K_TRACE_HDR_LEN + payload_len;
}

Q9K_API uint32_t q9k_trace_build_lost_record(uint8_t *out, uint16_t pid, uint32_t tick,
                                             uint16_t fine_time, uint32_t lost_count)
{
    if (out == NULL) {
        return 0U;
    }
    q9k_trace_put_header(out, (uint8_t)Q9K_TRACE_REC_LOST,
                         (uint8_t)(Q9K_TRACE_HDR_LEN + 4U),
                         0U, 0U, pid, tick, fine_time);
    q9k_write_u32_be(out + Q9K_TRACE_HDR_LEN, lost_count);
    return Q9K_TRACE_HDR_LEN + 4U;
}

Q9K_API uint32_t q9k_trace_build_procinfo_record(uint8_t *out, uint16_t pid, uint32_t tick,
                                                 uint16_t fine_time, uint16_t user)
{
    if (out == NULL) {
        return 0U;
    }
    q9k_trace_put_header(out, (uint8_t)Q9K_TRACE_REC_PROCINFO,
                         (uint8_t)(Q9K_TRACE_HDR_LEN + 2U),
                         0U, 0U, pid, tick, fine_time);
    q9k_write_u16_be(out + Q9K_TRACE_HDR_LEN, user);
    return Q9K_TRACE_HDR_LEN + 2U;
}

Q9K_API uint32_t q9k_trace_build_timebase_record(uint8_t *out, uint32_t tick, uint16_t fine_time,
                                                 uint32_t time_raw)
{
    if (out == NULL) {
        return 0U;
    }
    q9k_trace_put_header(out, (uint8_t)Q9K_TRACE_REC_TIMEBASE,
                         (uint8_t)(Q9K_TRACE_HDR_LEN + 4U),
                         0U, 0U, 0U, tick, fine_time);
    q9k_write_u32_be(out + Q9K_TRACE_HDR_LEN, time_raw);
    return Q9K_TRACE_HDR_LEN + 4U;
}

Q9K_API int q9k_trace_decode_header(const uint8_t *rec, Q9K_TraceRecHdr *hdr)
{
    if (rec == NULL || hdr == NULL) {
        return Q9K_FALSE;
    }
    hdr->rec_type = rec[0];
    hdr->rec_len = rec[1];
    hdr->code = rec[2];
    hdr->flags = rec[3];
    hdr->pid = q9k_read_u16_be(rec + 4);
    hdr->tick = q9k_read_u32_be(rec + 6);
    hdr->fine_time = q9k_read_u16_be(rec + 10);
    return Q9K_TRUE;
}

Q9K_API uint32_t q9k_trace_lost_formatter(uint8_t *out, uint32_t lost_count, void *ctx)
{
    (void)ctx;
    return q9k_trace_build_lost_record(out, 0U, 0U, 0U, lost_count);
}
