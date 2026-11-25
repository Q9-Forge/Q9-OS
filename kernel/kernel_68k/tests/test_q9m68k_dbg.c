//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_dbg.c
//
// Description:  Host test of the ring buffer (q9m68k_ringbuf.c) and of the trace record format and
//               filter logic (q9m68k_trace.c); see docs/DEBUG_KONZEPT, section 2.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <string.h>

#include "q9m68k_ringbuf.c"
#include "q9m68k_trace.c"

static int failures;

//-------------------------------------------------------------------------------------------------
// Function:     check
// Description:  Compares a value with the expected one and counts failures.
// Parameter:    const char *label
//               unsigned long got
//               unsigned long want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void check(const char *label, unsigned long got, unsigned long want)
{
    if (got == want) {
        printf("[OK]   %-62s = %lu\n", label, got);
    } else {
        printf("[FAIL] %-62s = %lu (expected %lu)\n", label, got, want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     checkInt
// Description:  Like check, for int values.
// Parameter:    const char *label
//               int got
//               int want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkInt(const char *label, int got, int want)
{
    check(label, (unsigned long)got, (unsigned long)want);
}

// Ring buffer

//-------------------------------------------------------------------------------------------------
// Function:     test_ringbuf_basic
// Description:  Write, read and counters of one record.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_ringbuf_basic(void)
{
    Q9RingBuf rb;
    Q9_u8 mem[64];
    Q9_u8 rec[12] = { 1, 12, 0x03, 0, 0, 7, 0, 0, 0, 100, 0, 5 };
    Q9_u8 out[64];
    Q9_u32 n;

    Q9RingBufInit(&rb, mem, sizeof mem, 0, "trace", Q9RB_MODE_OVERWRITE);
    checkInt("ringbuf: init used=0", (int)rb.used, 0);

    checkInt("ringbuf: write ok", Q9RingBufWrite(&rb, rec, sizeof rec), 1);
    check("ringbuf: used after one record", rb.used, sizeof rec);
    check("ringbuf: writtenCount", rb.writtenCount, 1);

    n = Q9RingBufRead(&rb, out, sizeof out, 0);
    check("ringbuf: bytes read", n, sizeof rec);
    checkInt("ringbuf: content matches", memcmp(out, rec, sizeof rec) == 0, 1);
    check("ringbuf: used after read = 0", rb.used, 0);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_ringbuf_wrap_overwrite
// Description:  Overwrite mode drops the oldest records.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_ringbuf_wrap_overwrite(void)
{
    Q9RingBuf rb;
    Q9_u8 mem[20];  // does NOT fit two 12-byte records: forces overwriting
    Q9_u8 recA[12] = { 1, 12, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0 };
    Q9_u8 recB[12] = { 1, 12, 2, 0, 0, 2, 0, 0, 0, 2, 0, 0 };
    Q9_u8 recC[12] = { 1, 12, 3, 0, 0, 3, 0, 0, 0, 3, 0, 0 };
    Q9_u8 out[64];
    Q9_u32 lost = 0;
    Q9TraceRecHdr hdr;

    Q9RingBufInit(&rb, mem, sizeof mem, 0, "trace", Q9RB_MODE_OVERWRITE);
    Q9RingBufWrite(&rb, recA, sizeof recA);
    Q9RingBufWrite(&rb, recB, sizeof recB);  // 24 bytes needed, buffer has 20 -> recA is dropped
    check("ringbuf overwrite: lostCount after the second write", rb.lostCount, 1);

    Q9RingBufWrite(&rb, recC, sizeof recC);
    check("ringbuf overwrite: lostCount after the third write", rb.lostCount, 2);

    Q9RingBufRead(&rb, out, sizeof out, &lost);
    check("ringbuf overwrite: read reports lost records", lost, 2);
    Q9TraceDecodeHeader(out, &hdr);
    check("ringbuf overwrite: oldest remaining record is C (not A/B)", hdr.code, 3);
}

// In overwrite mode the read position moves with the dropped records AND a recognizable lost
// marker record stands at the new read position, before any old or new data. Buffer of 48
// bytes (four 12-byte records) filled with A, B, C, D, then E: A, B, C are dropped, D survives.
//-------------------------------------------------------------------------------------------------
// Function:     test_ringbuf_overwrite_lost_marker
// Description:  Lost marker record at the read position after overwriting.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_ringbuf_overwrite_lost_marker(void)
{
    Q9RingBuf rb;
    Q9_u8 mem[48];
    Q9_u8 recA[12] = { 1, 12, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0 };
    Q9_u8 recB[12] = { 1, 12, 2, 0, 0, 2, 0, 0, 0, 2, 0, 0 };
    Q9_u8 recC[12] = { 1, 12, 3, 0, 0, 3, 0, 0, 0, 3, 0, 0 };
    Q9_u8 recD[12] = { 1, 12, 4, 0, 0, 4, 0, 0, 0, 4, 0, 0 };
    Q9_u8 recE[12] = { 1, 12, 5, 0, 0, 5, 0, 0, 0, 5, 0, 0 };
    Q9_u8 out[64];
    Q9_u32 n;
    Q9TraceRecHdr hdr;

    Q9RingBufInit(&rb, mem, sizeof mem, 0, "trace", Q9RB_MODE_OVERWRITE);
    Q9RingBufSetLostFormatter(&rb, Q9TraceLostRecordFormatter);

    Q9RingBufWrite(&rb, recA, sizeof recA);
    Q9RingBufWrite(&rb, recB, sizeof recB);
    Q9RingBufWrite(&rb, recC, sizeof recC);
    Q9RingBufWrite(&rb, recD, sizeof recD);  // buffer exactly full now (48/48)
    check("marker: buffer exactly full before the overflow", rb.used, 48);

    checkInt("marker: fifth record (E) is still accepted", Q9RingBufWrite(&rb, recE, sizeof recE), 1);
    check("marker: lostCount = 3 (A, B, C dropped, D survives)", rb.lostCount, 3);

    n = Q9RingBufRead(&rb, out, sizeof out, 0);

    // The first record read MUST be the marker (type 5), not D.
    Q9TraceDecodeHeader(out, &hdr);
    checkInt("marker: first record read is the lost marker", hdr.recType, Q9TRACE_REC_LOST);
    check("marker: the marker names the right count (3)", ((Q9_u32)out[12] << 24) | ((Q9_u32)out[13] << 16) |
          ((Q9_u32)out[14] << 8) | out[15], 3);

    // D MUST follow right behind, intact.
    Q9TraceDecodeHeader(out + hdr.recLen, &hdr);
    checkInt("marker: second record read is D, intact", hdr.code, 4);

    // Third, the newly written record E.
    {
        Q9_u32 off2 = 16 + 12;  // marker (16) + D (12)
        Q9TraceDecodeHeader(out + off2, &hdr);
        checkInt("marker: third record read is E", hdr.code, 5);
    }

    check("marker: bytes read in total = marker + D + E (16+12+12)", n, 40);
    check("marker: used after reading everything = 0", rb.used, 0);
}

// Without a formatter (default) only the counter is kept, no marker in the data stream (the
// expectation of test_ringbuf_wrap_overwrite relies on that).
//-------------------------------------------------------------------------------------------------
// Function:     test_ringbuf_overwrite_no_formatter_no_marker
// Description:  No marker without a formatter.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_ringbuf_overwrite_no_formatter_no_marker(void)
{
    Q9RingBuf rb;
    Q9_u8 mem[20];
    Q9_u8 recA[12] = { 1, 12, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0 };
    Q9_u8 recB[12] = { 1, 12, 2, 0, 0, 2, 0, 0, 0, 2, 0, 0 };
    Q9_u8 out[64];
    Q9TraceRecHdr hdr;

    Q9RingBufInit(&rb, mem, sizeof mem, 0, "trace", Q9RB_MODE_OVERWRITE);
    // No Q9RingBufSetLostFormatter call here, on purpose.
    Q9RingBufWrite(&rb, recA, sizeof recA);
    Q9RingBufWrite(&rb, recB, sizeof recB);  // 24 bytes needed, 20 present -> A is dropped

    Q9RingBufRead(&rb, out, sizeof out, 0);
    Q9TraceDecodeHeader(out, &hdr);
    checkInt("without formatter: the first record read is B directly (no marker)", hdr.code, 2);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_ringbuf_halt_mode
// Description:  Halt mode drops new records when full.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_ringbuf_halt_mode(void)
{
    Q9RingBuf rb;
    Q9_u8 mem[20];
    Q9_u8 recA[12] = { 1, 12, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0 };
    Q9_u8 recB[12] = { 1, 12, 2, 0, 0, 2, 0, 0, 0, 2, 0, 0 };

    Q9RingBufInit(&rb, mem, sizeof mem, 0, "trace", Q9RB_MODE_HALT);
    checkInt("ringbuf halt: first record is accepted", Q9RingBufWrite(&rb, recA, sizeof recA), 1);
    checkInt("ringbuf halt: second record (too large) is dropped", Q9RingBufWrite(&rb, recB, sizeof recB), 0);
    check("ringbuf halt: lostCount counts the drop", rb.lostCount, 1);
    check("ringbuf halt: writtenCount stays 1", rb.writtenCount, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_ringbuf_wraparound_offset
// Description:  Offsets wrap around the buffer end.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_ringbuf_wraparound_offset(void)
{
    Q9RingBuf rb;
    Q9_u8 mem[16];
    Q9_u8 rec[8] = { 1, 8, 9, 0, 0, 9, 0, 0 };
    Q9_u8 out[64];
    int i;

    Q9RingBufInit(&rb, mem, sizeof mem, 0, "trace", Q9RB_MODE_OVERWRITE);
    // Write/read several times so the offsets really pass the buffer end.
    for (i = 0; i < 5; i++) {
        Q9RingBufWrite(&rb, rec, sizeof rec);
        Q9RingBufRead(&rb, out, sizeof out, 0);
    }
    checkInt("ringbuf wraparound: intact after several rounds", memcmp(out, rec, sizeof rec) == 0, 1);
    check("ringbuf wraparound: writtenCount=5", rb.writtenCount, 5);
}

// Record format

//-------------------------------------------------------------------------------------------------
// Function:     test_record_roundtrip
// Description:  Builds and decodes an entry record.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_record_roundtrip(void)
{
    Q9_u8 buf[Q9TRACE_MAX_REC];
    Q9_u8 payload[2] = { 0xAA, 0xBB };
    Q9_u32 len;
    Q9TraceRecHdr hdr;

    len = Q9TraceBuildRecord(buf, Q9TRACE_REC_ENTRY, 0x03, 2, 0,
                              7, 0x00000064, 0x0005, payload, sizeof payload);
    check("record: length = head + payload", len, Q9TRACE_HDR_LEN + 2);

    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("record: record type", hdr.recType, Q9TRACE_REC_ENTRY);
    check("record: record length in the head", hdr.recLen, len);
    checkInt("record: callcode", hdr.code, 0x03);
    checkInt("record: depth in flags", hdr.flags & Q9TRACE_FLAG_DEPTH_MASK, 2);
    checkInt("record: carry not set", (hdr.flags & Q9TRACE_FLAG_CARRY) != 0, 0);
    check("record: process id", hdr.pid, 7);
    check("record: tick counter", hdr.tick, 0x64);
    check("record: fine time", hdr.fineTime, 5);
    checkInt("record: payload byte 0", buf[Q9TRACE_HDR_LEN + 0], 0xAA);
    checkInt("record: payload byte 1", buf[Q9TRACE_HDR_LEN + 1], 0xBB);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_record_return_carry
// Description:  Return record with carry.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_record_return_carry(void)
{
    Q9_u8 buf[Q9TRACE_MAX_REC];
    Q9TraceRecHdr hdr;

    Q9TraceBuildRecord(buf, Q9TRACE_REC_RETURN, 0x03, 0, 1, 7, 1, 0, 0, 0);
    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("record return: carry bit set", (hdr.flags & Q9TRACE_FLAG_CARRY) != 0, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_record_truncation
// Description:  A too long payload is cut and flagged.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_record_truncation(void)
{
    Q9_u8 buf[Q9TRACE_MAX_REC];
    Q9_u8 bigPayload[Q9TRACE_MAX_REC];  // surely too large
    Q9_u32 len;
    Q9TraceRecHdr hdr;

    memset(bigPayload, 0x7e, sizeof bigPayload);
    len = Q9TraceBuildRecord(buf, Q9TRACE_REC_ENTRY, 1, 0, 0, 1, 0, 0,
                              bigPayload, sizeof bigPayload);
    check("record truncation: length cut to MAX_REC", len, Q9TRACE_MAX_REC);
    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("record truncation: bit 5 set", (hdr.flags & Q9TRACE_FLAG_TRUNC) != 0, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_record_lost_procinfo_timebase
// Description:  Lost, process info and time base records.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_record_lost_procinfo_timebase(void)
{
    Q9_u8 buf[Q9TRACE_MAX_REC];
    Q9_u32 len;
    Q9TraceRecHdr hdr;

    len = Q9TraceBuildLostRecord(buf, 0, 42, 1, 3);
    check("lost: length", len, Q9TRACE_HDR_LEN + 4);
    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("lost: record type", hdr.recType, Q9TRACE_REC_LOST);
    check("lost: count in the payload", ((Q9_u32)buf[12] << 24) | ((Q9_u32)buf[13] << 16) |
          ((Q9_u32)buf[14] << 8) | buf[15], 3);

    len = Q9TraceBuildProcInfoRecord(buf, 9, 1, 0, 0x0105);
    check("procinfo: length", len, Q9TRACE_HDR_LEN + 2);
    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("procinfo: record type", hdr.recType, Q9TRACE_REC_PROCINFO);
    check("procinfo: process id", hdr.pid, 9);
    check("procinfo: user packed", ((Q9_u16)buf[12] << 8) | buf[13], 0x0105);

    len = Q9TraceBuildTimeBaseRecord(buf, 1000, 7, 0x12345678UL);
    check("timebase: length", len, Q9TRACE_HDR_LEN + 4);
    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("timebase: record type", hdr.recType, Q9TRACE_REC_TIMEBASE);
    check("timebase: Tick", hdr.tick, 1000);
}

// Filter

//-------------------------------------------------------------------------------------------------
// Function:     test_filter_default_allows_all
// Description:  The default filter lets everything through.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_filter_default_allows_all(void)
{
    Q9TraceFilter f;
    Q9TraceEvent ev;

    Q9TraceFilterInit(&f);
    memset(&ev, 0, sizeof ev);
    ev.recType = Q9TRACE_REC_ENTRY;
    ev.code = 0x03;
    ev.pid = 7;
    ev.path = 0xffff;

    checkInt("filter default: service entry allowed", Q9TraceShouldLog(&f, &ev), 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_filter_syscall_mask
// Description:  The service call mask.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_filter_syscall_mask(void)
{
    Q9TraceFilter f;
    Q9TraceEvent ev;

    Q9TraceFilterInit(&f);
    Q9TraceMaskClear(f.syscallMask, 0x03);
    memset(&ev, 0, sizeof ev);
    ev.recType = Q9TRACE_REC_ENTRY;
    ev.code = 0x03;
    ev.path = 0xffff;

    checkInt("filter mask: a masked callcode is dropped", Q9TraceShouldLog(&f, &ev), 0);

    ev.code = 0x04;
    checkInt("filter mask: another callcode stays allowed", Q9TraceShouldLog(&f, &ev), 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_filter_pid_user_path
// Description:  Process, user and path filters.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_filter_pid_user_path(void)
{
    Q9TraceFilter f;
    Q9TraceEvent ev;

    Q9TraceFilterInit(&f);
    f.pid = 5;
    memset(&ev, 0, sizeof ev);
    ev.recType = Q9TRACE_REC_ENTRY;
    ev.code = 1;
    ev.path = 0xffff;
    ev.pid = 7;
    checkInt("filter pid: wrong process dropped", Q9TraceShouldLog(&f, &ev), 0);
    ev.pid = 5;
    checkInt("filter pid: right process allowed", Q9TraceShouldLog(&f, &ev), 1);

    Q9TraceFilterInit(&f);
    f.user = 0x0005;
    ev.pid = 0;
    ev.user = 0x0007;
    checkInt("filter user: wrong user dropped", Q9TraceShouldLog(&f, &ev), 0);
    ev.user = 0x0005;
    checkInt("filter user: right user allowed", Q9TraceShouldLog(&f, &ev), 1);

    Q9TraceFilterInit(&f);
    f.path = 3;
    ev.user = 0;
    ev.path = 4;
    checkInt("filter path: wrong path dropped", Q9TraceShouldLog(&f, &ev), 0);
    ev.path = 3;
    checkInt("filter path: right path allowed", Q9TraceShouldLog(&f, &ev), 1);
    ev.path = 0xffff;  // no path known (e.g. internal record) -> filter does not apply
    checkInt("filter path: unknown path is not filtered", Q9TraceShouldLog(&f, &ev), 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_filter_error_only
// Description:  The "errors only" filter.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_filter_error_only(void)
{
    Q9TraceFilter f;
    Q9TraceEvent ev;

    Q9TraceFilterInit(&f);
    f.errorOnly = 1;
    memset(&ev, 0, sizeof ev);
    ev.path = 0xffff;

    ev.recType = Q9TRACE_REC_RETURN;
    ev.carrySet = 0;
    checkInt("filter error-only: successful return dropped", Q9TraceShouldLog(&f, &ev), 0);
    ev.carrySet = 1;
    checkInt("filter error-only: failed return allowed", Q9TraceShouldLog(&f, &ev), 1);

    ev.recType = Q9TRACE_REC_ENTRY;
    checkInt("filter error-only: entry record itself never dropped", Q9TraceShouldLog(&f, &ev), 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_filter_detail_level
// Description:  Internal functions need detail level 3.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_filter_detail_level(void)
{
    Q9TraceFilter f;
    Q9TraceEvent ev;

    Q9TraceFilterInit(&f);
    Q9TraceMaskSet(f.internalMask, 5);  // the mask allows it, the detail level still decides
    memset(&ev, 0, sizeof ev);
    ev.recType = Q9TRACE_REC_INTERN_ENTRY;
    ev.code = 5;
    ev.path = 0xffff;

    f.detail = 1;
    checkInt("filter detail 1: internal function dropped", Q9TraceShouldLog(&f, &ev), 0);
    f.detail = 2;
    checkInt("filter detail 2: internal function still dropped", Q9TraceShouldLog(&f, &ev), 0);
    f.detail = 3;
    checkInt("filter detail 3: internal function allowed", Q9TraceShouldLog(&f, &ev), 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_mask_helpers
// Description:  Mask set/clear/test.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_mask_helpers(void)
{
    Q9_u8 mask[Q9TRACE_MASK_BYTES];
    memset(mask, 0, sizeof mask);
    checkInt("mask: freshly cleared -> bit 0x7f off", Q9TraceMaskTest(mask, 0x7f), 0);
    Q9TraceMaskSet(mask, 0x7f);
    checkInt("mask: after set -> bit 0x7f on", Q9TraceMaskTest(mask, 0x7f), 1);
    checkInt("mask: neighbour bit 0x7e untouched", Q9TraceMaskTest(mask, 0x7e), 0);
    Q9TraceMaskClear(mask, 0x7f);
    checkInt("mask: after clear -> bit 0x7f off again", Q9TraceMaskTest(mask, 0x7f), 0);
    Q9TraceMaskSet(mask, 255);
    checkInt("mask: highest callcode (255) reachable", Q9TraceMaskTest(mask, 255), 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all tests.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    test_ringbuf_basic();
    test_ringbuf_wrap_overwrite();
    test_ringbuf_overwrite_lost_marker();
    test_ringbuf_overwrite_no_formatter_no_marker();
    test_ringbuf_halt_mode();
    test_ringbuf_wraparound_offset();
    test_record_roundtrip();
    test_record_return_carry();
    test_record_truncation();
    test_record_lost_procinfo_timebase();
    test_filter_default_allows_all();
    test_filter_syscall_mask();
    test_filter_pid_user_path();
    test_filter_error_only();
    test_filter_detail_level();
    test_mask_helpers();

    if (failures == 0) {
        printf("\nALL TESTS OK\n");
        return 0;
    }
    printf("\n%d FAILURES\n", failures);
    return 1;
}
