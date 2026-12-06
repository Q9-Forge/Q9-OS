/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_trace.c
 *
 * Description:  Host unit tests for kernel_common/q9k_trace (filter defaults, bitmask bounds,
 *               event filtering, 12-byte big-endian record encoding/decoding, truncation, and
 *               integration with q9k_ringbuf via q9k_trace_lost_formatter).
 * Owner:        afoe / isa
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | isa
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include <stdio.h>
#include <string.h>

#include "q9k_trace.h"
#include "q9k_ringbuf.h"

static int g_failures = 0;

static void check(const char *name, int cond)
{
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", name);
        ++g_failures;
    }
}

static void test_filter_and_masks(void)
{
    Q9K_TraceFilter f;
    uint32_t c;

    q9k_trace_filter_init(NULL);
    q9k_trace_filter_init(&f);

    check("default pid", f.pid == 0U);
    check("default user", f.user == 0U);
    check("default path", f.path == (uint16_t)Q9K_TRACE_PATH_ANY);
    check("default file_id", f.file_id == 0U);
    check("default error_only", f.error_only == 0U);
    check("default detail", f.detail == 1U);

    for (c = 0U; c < 256U; ++c) {
        check("default syscall bit set", q9k_trace_mask_test(f.syscall_mask, c) == Q9K_TRUE);
        check("default internal bit clear", q9k_trace_mask_test(f.internal_mask, c) == Q9K_FALSE);
    }

    q9k_trace_mask_clear(f.syscall_mask, 0U);
    q9k_trace_mask_clear(f.syscall_mask, 7U);
    q9k_trace_mask_clear(f.syscall_mask, 8U);
    q9k_trace_mask_clear(f.syscall_mask, 255U);
    check("clear 0", q9k_trace_mask_test(f.syscall_mask, 0U) == Q9K_FALSE);
    check("keep 1", q9k_trace_mask_test(f.syscall_mask, 1U) == Q9K_TRUE);
    check("clear 7", q9k_trace_mask_test(f.syscall_mask, 7U) == Q9K_FALSE);
    check("clear 8", q9k_trace_mask_test(f.syscall_mask, 8U) == Q9K_FALSE);
    check("clear 255", q9k_trace_mask_test(f.syscall_mask, 255U) == Q9K_FALSE);
    check("keep 254", q9k_trace_mask_test(f.syscall_mask, 254U) == Q9K_TRUE);

    q9k_trace_mask_set(f.internal_mask, 0U);
    q9k_trace_mask_set(f.internal_mask, 13U);
    q9k_trace_mask_set(f.internal_mask, 255U);
    check("set 0", q9k_trace_mask_test(f.internal_mask, 0U) == Q9K_TRUE);
    check("set 13", q9k_trace_mask_test(f.internal_mask, 13U) == Q9K_TRUE);
    check("set 255", q9k_trace_mask_test(f.internal_mask, 255U) == Q9K_TRUE);

    /* Bounds and NULL safety */
    q9k_trace_mask_set(NULL, 5U);
    q9k_trace_mask_clear(NULL, 5U);
    check("test NULL", q9k_trace_mask_test(NULL, 5U) == Q9K_FALSE);
    q9k_trace_mask_set(f.internal_mask, 256U);
    q9k_trace_mask_clear(f.syscall_mask, 256U);
    check("test oob 256", q9k_trace_mask_test(f.syscall_mask, 256U) == Q9K_FALSE);
    check("test oob max", q9k_trace_mask_test(f.syscall_mask, (uint32_t)0xFFFFFFFFU) == Q9K_FALSE);
}

static void test_should_log(void)
{
    Q9K_TraceFilter f;
    Q9K_TraceEvent ev;

    q9k_trace_filter_init(&f);
    memset(&ev, 0, sizeof(ev));
    ev.rec_type = (uint8_t)Q9K_TRACE_REC_ENTRY;
    ev.code = 0x84U;
    ev.pid = 7U;
    ev.user = 0x0102U;
    ev.path = 3U;
    ev.file_id = 0x12345678U;
    ev.is_return = 0;
    ev.carry_set = 0;

    check("NULL filter", q9k_trace_should_log(NULL, &ev) == Q9K_FALSE);
    check("NULL event", q9k_trace_should_log(&f, NULL) == Q9K_FALSE);
    check("default entry logs", q9k_trace_should_log(&f, &ev) == Q9K_TRUE);

    /* Syscall mask */
    q9k_trace_mask_clear(f.syscall_mask, 0x84U);
    check("cleared syscall drops", q9k_trace_should_log(&f, &ev) == Q9K_FALSE);
    q9k_trace_mask_set(f.syscall_mask, 0x84U);

    /* PID filter */
    f.pid = 8U;
    check("pid mismatch drops", q9k_trace_should_log(&f, &ev) == Q9K_FALSE);
    f.pid = 7U;
    check("pid match logs", q9k_trace_should_log(&f, &ev) == Q9K_TRUE);

    /* User filter */
    f.user = 0x0103U;
    check("user mismatch drops", q9k_trace_should_log(&f, &ev) == Q9K_FALSE);
    f.user = 0x0102U;
    check("user match logs", q9k_trace_should_log(&f, &ev) == Q9K_TRUE);

    /* Path filter (ANY on event still passes) */
    f.path = 4U;
    check("path mismatch drops", q9k_trace_should_log(&f, &ev) == Q9K_FALSE);
    ev.path = (uint16_t)Q9K_TRACE_PATH_ANY;
    check("unknown event path passes", q9k_trace_should_log(&f, &ev) == Q9K_TRUE);
    ev.path = 4U;
    check("path match logs", q9k_trace_should_log(&f, &ev) == Q9K_TRUE);

    /* File ID filter (0 on event still passes) */
    f.file_id = 0x99999999U;
    check("file_id mismatch drops", q9k_trace_should_log(&f, &ev) == Q9K_FALSE);
    ev.file_id = 0U;
    check("unknown event file_id passes", q9k_trace_should_log(&f, &ev) == Q9K_TRUE);
    ev.file_id = 0x99999999U;
    check("file_id match logs", q9k_trace_should_log(&f, &ev) == Q9K_TRUE);

    /* error_only */
    f.error_only = 1U;
    check("error_only keeps entry", q9k_trace_should_log(&f, &ev) == Q9K_TRUE);
    ev.rec_type = (uint8_t)Q9K_TRACE_REC_RETURN;
    ev.is_return = 1;
    ev.carry_set = 0;
    check("error_only drops ok return", q9k_trace_should_log(&f, &ev) == Q9K_FALSE);
    ev.carry_set = 1;
    check("error_only keeps error return", q9k_trace_should_log(&f, &ev) == Q9K_TRUE);

    /* Internal events need detail >= 3 and internal_mask bit */
    ev.rec_type = (uint8_t)Q9K_TRACE_REC_INTERN_ENTRY;
    ev.code = 5U;
    ev.carry_set = 0;
    f.detail = 2U;
    q9k_trace_mask_set(f.internal_mask, 5U);
    check("internal detail 2 drops", q9k_trace_should_log(&f, &ev) == Q9K_FALSE);
    f.detail = 3U;
    check("internal detail 3 logs", q9k_trace_should_log(&f, &ev) == Q9K_TRUE);
    q9k_trace_mask_clear(f.internal_mask, 5U);
    check("internal mask cleared drops", q9k_trace_should_log(&f, &ev) == Q9K_FALSE);
    q9k_trace_mask_set(f.internal_mask, 5U);
    ev.rec_type = (uint8_t)Q9K_TRACE_REC_INTERN_RETURN;
    check("internal return ok dropped under error_only", q9k_trace_should_log(&f, &ev) == Q9K_FALSE);
    ev.carry_set = 1;
    check("internal return error kept under error_only", q9k_trace_should_log(&f, &ev) == Q9K_TRUE);
}

static void test_build_and_decode(void)
{
    uint8_t buf[Q9K_TRACE_MAX_REC];
    uint8_t big_payload[80];
    Q9K_TraceRecHdr hdr;
    uint32_t len;
    uint32_t i;

    for (i = 0U; i < sizeof(big_payload); ++i) {
        big_payload[i] = (uint8_t)(0xA0U + (i & 0x3FU));
    }

    /* Invalid calls */
    check("build NULL out", q9k_trace_build_record(NULL, (uint8_t)Q9K_TRACE_REC_ENTRY,
                                                   1U, 0U, 0, 1U, 2U, 3U, NULL, 0U) == 0U);
    check("build NULL payload with len", q9k_trace_build_record(buf, (uint8_t)Q9K_TRACE_REC_ENTRY,
                                                                1U, 0U, 0, 1U, 2U, 3U, NULL, 4U) == 0U);
    check("build invalid type 0", q9k_trace_build_record(buf, 0U, 1U, 0U, 0, 1U, 2U, 3U, NULL, 0U) == 0U);
    check("build invalid type LOST", q9k_trace_build_record(buf, (uint8_t)Q9K_TRACE_REC_LOST,
                                                            1U, 0U, 0, 1U, 2U, 3U, NULL, 0U) == 0U);
    check("decode NULL rec", q9k_trace_decode_header(NULL, &hdr) == Q9K_FALSE);
    check("decode NULL hdr", q9k_trace_decode_header(buf, NULL) == Q9K_FALSE);

    /* Normal return record with depth masking & carry */
    len = q9k_trace_build_record(buf, (uint8_t)Q9K_TRACE_REC_RETURN, 0x8AU,
                                 0x35U, 1, 0x0123U, (uint32_t)0x11223344U, 0x5566U,
                                 big_payload, 4U);
    check("return rec len", len == 16U);
    check("wire byte 0 type", buf[0] == (uint8_t)Q9K_TRACE_REC_RETURN);
    check("wire byte 1 len", buf[1] == 16U);
    check("wire byte 2 code", buf[2] == 0x8AU);
    check("wire byte 3 flags", buf[3] == (uint8_t)(0x05U | Q9K_TRACE_FLAG_CARRY));
    check("wire pid hi", buf[4] == 0x01U);
    check("wire pid lo", buf[5] == 0x23U);
    check("wire tick b0", buf[6] == 0x11U);
    check("wire tick b3", buf[9] == 0x44U);
    check("wire fine hi", buf[10] == 0x55U);
    check("wire fine lo", buf[11] == 0x66U);
    check("wire payload 0", buf[12] == big_payload[0]);
    check("wire payload 3", buf[15] == big_payload[3]);

    check("decode return ok", q9k_trace_decode_header(buf, &hdr) == Q9K_TRUE);
    check("hdr type", hdr.rec_type == (uint8_t)Q9K_TRACE_REC_RETURN);
    check("hdr len", hdr.rec_len == 16U);
    check("hdr code", hdr.code == 0x8AU);
    check("hdr flags", hdr.flags == (uint8_t)(0x05U | Q9K_TRACE_FLAG_CARRY));
    check("hdr pid", hdr.pid == 0x0123U);
    check("hdr tick", hdr.tick == (uint32_t)0x11223344U);
    check("hdr fine_time", hdr.fine_time == 0x5566U);

    /* Truncation when payload exceeds Q9K_TRACE_MAX_REC - Q9K_TRACE_HDR_LEN */
    len = q9k_trace_build_record(buf, (uint8_t)Q9K_TRACE_REC_ENTRY, 0x01U,
                                 2U, 0, 9U, 100U, 200U, big_payload, sizeof(big_payload));
    check("trunc len capped to MAX_REC", len == Q9K_TRACE_MAX_REC);
    check("decode trunc ok", q9k_trace_decode_header(buf, &hdr) == Q9K_TRUE);
    check("trunc flag set", (hdr.flags & Q9K_TRACE_FLAG_TRUNC) != 0U);
    check("trunc depth preserved", (hdr.flags & Q9K_TRACE_FLAG_DEPTH_MASK) == 2U);
    check("trunc last byte", buf[Q9K_TRACE_MAX_REC - 1U] == big_payload[Q9K_TRACE_MAX_REC - Q9K_TRACE_HDR_LEN - 1U]);

    /* Control records: LOST, PROCINFO, TIMEBASE */
    check("lost NULL", q9k_trace_build_lost_record(NULL, 1U, 2U, 3U, 4U) == 0U);
    len = q9k_trace_build_lost_record(buf, 42U, (uint32_t)0xCAFEBABEU, 7U, (uint32_t)0x01020304U);
    check("lost len 16", len == 16U);
    check("decode lost", q9k_trace_decode_header(buf, &hdr) == Q9K_TRUE);
    check("lost type", hdr.rec_type == (uint8_t)Q9K_TRACE_REC_LOST);
    check("lost pid", hdr.pid == 42U);
    check("lost count BE", q9k_read_u32_be(buf + 12) == (uint32_t)0x01020304U);

    check("procinfo NULL", q9k_trace_build_procinfo_record(NULL, 1U, 2U, 3U, 4U) == 0U);
    len = q9k_trace_build_procinfo_record(buf, 11U, 22U, 33U, 0x0405U);
    check("procinfo len 14", len == 14U);
    check("decode procinfo", q9k_trace_decode_header(buf, &hdr) == Q9K_TRUE);
    check("procinfo type", hdr.rec_type == (uint8_t)Q9K_TRACE_REC_PROCINFO);
    check("procinfo user BE", q9k_read_u16_be(buf + 12) == 0x0405U);

    check("timebase NULL", q9k_trace_build_timebase_record(NULL, 1U, 2U, 3U) == 0U);
    len = q9k_trace_build_timebase_record(buf, 500U, 99U, (uint32_t)0x20261206U);
    check("timebase len 16", len == 16U);
    check("decode timebase", q9k_trace_decode_header(buf, &hdr) == Q9K_TRUE);
    check("timebase type", hdr.rec_type == (uint8_t)Q9K_TRACE_REC_TIMEBASE);
    check("timebase pid 0", hdr.pid == 0U);
    check("timebase raw BE", q9k_read_u32_be(buf + 12) == (uint32_t)0x20261206U);
}

static void test_ringbuf_integration(void)
{
    uint8_t storage[48];
    uint8_t rec[Q9K_TRACE_MAX_REC];
    uint8_t out[64];
    Q9K_RingBuf rb;
    Q9K_TraceRecHdr hdr;
    uint32_t lost = 0U;
    uint32_t copied;
    uint32_t rlen;
    uint32_t i;

    q9k_ringbuf_init(&rb, storage, (uint32_t)sizeof(storage), 0U, "trace",
                     (uint8_t)Q9K_RB_MODE_OVERWRITE);
    q9k_ringbuf_set_lost_formatter(&rb, q9k_trace_lost_formatter, NULL);

    /* Write 4 records of 16 bytes into a 48-byte ring -> single overflow drops 2 records */
    for (i = 0U; i < 4U; ++i) {
        uint8_t pay[4];
        q9k_write_u32_be(pay, i);
        rlen = q9k_trace_build_record(rec, (uint8_t)Q9K_TRACE_REC_ENTRY, (uint8_t)(0x10U + i),
                                      0U, 0, 1U, 100U + i, 0U, pay, 4U);
        check("ringbuf write ok", q9k_ringbuf_write(&rb, rec, rlen) == Q9K_TRUE);
    }

    copied = q9k_ringbuf_read(&rb, out, (uint32_t)sizeof(out), &lost);
    check("ringbuf lost == 2", lost == 2U);
    check("ringbuf copied == 48", copied == 48U);
    check("first record is LOST marker", q9k_trace_decode_header(out, &hdr) == Q9K_TRUE &&
                                         hdr.rec_type == (uint8_t)Q9K_TRACE_REC_LOST &&
                                         hdr.rec_len == 16U);
    check("lost marker count matches this overflow", q9k_read_u32_be(out + 12) == 2U);
    check("second record is ENTRY 0x12", q9k_trace_decode_header(out + 16, &hdr) == Q9K_TRUE &&
                                         hdr.rec_type == (uint8_t)Q9K_TRACE_REC_ENTRY &&
                                         hdr.code == 0x12U &&
                                         hdr.rec_len == 16U);
    check("third record is ENTRY 0x13", q9k_trace_decode_header(out + 32, &hdr) == Q9K_TRUE &&
                                        hdr.rec_type == (uint8_t)Q9K_TRACE_REC_ENTRY &&
                                        hdr.code == 0x13U &&
                                        hdr.rec_len == 16U);
}

int main(void)
{
    test_filter_and_masks();
    test_should_log();
    test_build_and_decode();
    test_ringbuf_integration();

    if (g_failures != 0) {
        fprintf(stderr, "test_q9k_trace: %d failures\n", g_failures);
        return 1;
    }
    printf("test_q9k_trace: OK\n");
    return 0;
}
