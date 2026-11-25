//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_dbg_live.c
//
// Description:  Host test of the live kernel binding (q9m68k_dbg.c): Q$Q9Dbg sub functions, entry
//               and return hooks and boot setup, with all address cells redirected to a test
//               buffer.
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

#include "q9m68k_ringbuf.h"  // only for the Q9_u32/u16/u8 typedefs used by the stubs below

static unsigned char g_cells[0x400];
#define CELL(off) ((unsigned long)(g_cells + (off)))

// On this 64-bit host Q9_u32 has 8 bytes, so every cell needs at least 8 bytes distance to the
// next one. Here 16 bytes per scalar cell and 8 x 16 = $80 bytes per depth array; the real
// addresses in q9m68k_dbg.c are not affected.
#define Q9DBG_A_BUF_ADDR          CELL(0x000)
#define Q9DBG_A_BUF_SIZE          CELL(0x010)
#define Q9DBG_A_WRITE_OFF         CELL(0x020)
#define Q9DBG_A_READ_OFF          CELL(0x030)
#define Q9DBG_A_USED              CELL(0x040)
#define Q9DBG_A_WRITTEN           CELL(0x050)
#define Q9DBG_A_LOST              CELL(0x060)
#define Q9DBG_A_MODE              CELL(0x070)
#define Q9DBG_A_ENABLED           CELL(0x080)
#define Q9DBG_A_OUTMODE           CELL(0x090)
#define Q9DBG_A_SYSCALL_MASK      CELL(0x0A0)  // 32 bytes, up to $0BF
#define Q9DBG_A_INTERN_MASK       CELL(0x0C0)  // 32 bytes, up to $0DF
#define Q9DBG_A_FILT_PID          CELL(0x0E0)
#define Q9DBG_A_FILT_USER         CELL(0x0F0)
#define Q9DBG_A_FILT_PATH         CELL(0x100)
#define Q9DBG_A_FILT_FILEID       CELL(0x110)
#define Q9DBG_A_FILT_ERRONLY      CELL(0x120)
#define Q9DBG_A_FILT_DETAIL       CELL(0x130)
#define Q9DBG_A_TRAP_DEPTH        CELL(0x140)
#define Q9DBG_A_TRAP_CODE         CELL(0x150)  // 8 x $10 = $80 bytes, up to $1CF
#define Q9DBG_A_TRAP_PID          CELL(0x1D0)  // 8 x $10 = $80 bytes, up to $24F
#define Q9DBG_A_TRAP_TICK         CELL(0x250)  // 8 x $10 = $80 bytes, up to $2CF
#define Q9DBG_A_RET_CARRY         CELL(0x2D0)
#define Q9DBG_A_SVC_FN            CELL(0x2E0)
#define Q9DBG_A_SVC_D1            CELL(0x2F0)
#define Q9DBG_A_SVC_D2            CELL(0x300)
#define Q9DBG_A_SVC_D3            CELL(0x310)
#define Q9DBG_A_SVC_A0            CELL(0x320)
#define Q9DBG_A_SVC_OUT_D0        CELL(0x330)
#define Q9DBG_A_SVC_OUT_D1        CELL(0x340)
#define Q9DBG_A_SVC_OUT_D2        CELL(0x350)
#define Q9DBG_A_SVC_OUT_ERR       CELL(0x360)
#define Q9DBG_A_DISPATCH_CODE_LOW CELL(0x370)
#define Q9DBG_A_CUR_PROC          CELL(0x380)  // current process, 0 = unknown
#define Q9DBG_A_TICKS             CELL(0x390)  // tick counter
#define Q9DBG_A_REGS              CELL(0x3A0)  // pointer to D0, D1, D2, A0, A1

static unsigned long g_testNamePtr;
#define Q9DBG_SAVED_A0(regs) ((Q9_u32)g_testNamePtr)
#define Q9DBG_NAME_ADDR_LIMIT (~0UL)

// Fake allocator: always returns the test array (Q9M_ProcSRqMem has its own tests).
static unsigned char g_fakeTraceBuf[65536];
static int g_allocShouldFail;

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcSRqMem
// Description:  Stub: hands out the static trace buffer or fails on request.
// Parameter:    Q9_u32 requestedSize
//               Q9_u32 *outAddr
//               Q9_u32 *outSize
//               Q9_u16 *outError
// Return:       int
//-------------------------------------------------------------------------------------------------
int Q9M_ProcSRqMem(Q9_u32 requestedSize, Q9_u32 *outAddr, Q9_u32 *outSize, Q9_u16 *outError)
{
    if (g_allocShouldFail) {
        *outError = 0xED;  // Q$NoRAM, placeholder
        return 0;
    }
    *outAddr = (Q9_u32)(unsigned long)g_fakeTraceBuf;
    *outSize = requestedSize < sizeof g_fakeTraceBuf ? requestedSize : (Q9_u32)sizeof g_fakeTraceBuf;
    return 1;
}

#include "q9m68k_ringbuf.c"
#include "q9m68k_trace.c"
#include "q9m68k_dbg.c"

static int failures;

//-------------------------------------------------------------------------------------------------
// Function:     checkInt
// Description:  Compares an int with the expected one and counts failures.
// Parameter:    const char *label
//               int got
//               int want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkInt(const char *label, int got, int want)
{
    if (got == want) {
        printf("[OK]   %-62s = %d\n", label, got);
    } else {
        printf("[FAIL] %-62s = %d (expected %d)\n", label, got, want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     checkU32
// Description:  Compares a value with the expected one and counts failures.
// Parameter:    const char *label
//               Q9_u32 got
//               Q9_u32 want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkU32(const char *label, Q9_u32 got, Q9_u32 want)
{
    if (got == want) {
        printf("[OK]   %-62s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-62s = %lu (expected %lu)\n", label, (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     test_init_allocates_buffer
// Description:  Boot setup allocates the buffer.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_init_allocates_buffer(void)
{
    g_allocShouldFail = 0;
    Q9M_DbgInit();
    checkU32("init: buffer size granted (65536)", Q9M_GetU32(Q9DBG_A_BUF_SIZE), 65536UL);
    checkInt("init: buffer not enabled at first", (int)Q9M_GetU32(Q9DBG_A_ENABLED), 0);
    checkInt("init: depth 0 at first", (int)Q9M_GetU32(Q9DBG_A_TRAP_DEPTH), 0);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_init_handles_alloc_failure_gracefully
// Description:  A failed allocation leaves size 0.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_init_handles_alloc_failure_gracefully(void)
{
    g_allocShouldFail = 1;
    Q9M_DbgInit();
    checkU32("init (allocation fails): buffer size 0", Q9M_GetU32(Q9DBG_A_BUF_SIZE), 0);
    g_allocShouldFail = 0;
    Q9M_DbgInit();  // a real buffer again for the following tests
}

//-------------------------------------------------------------------------------------------------
// Function:     test_svc_version
// Description:  Version sub function.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_svc_version(void)
{
    int ok;
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_VERSION);
    ok = Q9M_SysFQ9DbgImpl();
    checkInt("Q$Q9Dbg version: success", ok, 1);
    checkU32("Q$Q9Dbg version: D0 = version number 1", Q9M_GetU32(Q9DBG_A_SVC_OUT_D0), 1);
    checkU32("Q$Q9Dbg version: D1 = buffer size", Q9M_GetU32(Q9DBG_A_SVC_OUT_D1), 65536UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_svc_trace_onoff_and_logging
// Description:  Trace switch and logging of one call.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_svc_trace_onoff_and_logging(void)
{
    int ok;
    Q9_u8 buf[256];
    Q9_u32 n;
    Q9TraceRecHdr hdr;

    // Trace off first: a simulated service call must log NOTHING.
    Q9M_PutU32(Q9DBG_A_DISPATCH_CODE_LOW, 0x03);  // Q$Fork
    Q9M_DbgLogEntryImpl();
    Q9M_PutU32(Q9DBG_A_RET_CARRY, 0);
    Q9M_DbgLogReturnImpl();
    checkU32("trace off: no record written", Q9M_GetU32(Q9DBG_A_WRITTEN), 0);

    // Switch on now.
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_TRACE_ONOFF);
    Q9M_PutU32(Q9DBG_A_SVC_D1, 1);
    ok = Q9M_SysFQ9DbgImpl();
    checkInt("Q$Q9Dbg trace on: success", ok, 1);

    Q9M_PutU32(Q9DBG_A_DISPATCH_CODE_LOW, 0x03);  // Q$Fork
    Q9M_DbgLogEntryImpl();
    Q9M_PutU32(Q9DBG_A_RET_CARRY, 0);
    Q9M_DbgLogReturnImpl();
    checkU32("trace on: two records written (entry + return)", Q9M_GetU32(Q9DBG_A_WRITTEN), 2);
    checkU32("trace on: depth 0 again after return", Q9M_GetU32(Q9DBG_A_TRAP_DEPTH), 0);

    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_RING_READ);
    Q9M_PutU32(Q9DBG_A_SVC_D2, sizeof buf);
    Q9M_PutU32(Q9DBG_A_SVC_D3, Q9DBG_RING_TRACE);
    Q9M_PutU32(Q9DBG_A_SVC_A0, (Q9_u32)(unsigned long)buf);
    ok = Q9M_SysFQ9DbgImpl();
    checkInt("Q$Q9Dbg ring buffer read: success", ok, 1);
    n = Q9M_GetU32(Q9DBG_A_SVC_OUT_D0);

    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("record 1 read: entry", hdr.recType, Q9TRACE_REC_ENTRY);
    checkInt("record 1 read: callcode Q$Fork (0x03)", hdr.code, 0x03);
    Q9TraceDecodeHeader(buf + hdr.recLen, &hdr);
    checkInt("record 2 read: return", hdr.recType, Q9TRACE_REC_RETURN);
    checkInt("record 2 read: carry not set", (hdr.flags & Q9TRACE_FLAG_CARRY) != 0, 0);
    (void)n;
}

//-------------------------------------------------------------------------------------------------
// Function:     test_nested_calls_depth_and_matching
// Description:  Nested calls: depth and entry/return matching.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_nested_calls_depth_and_matching(void)
{
    Q9_u8 buf[256];
    Q9_u32 n;
    Q9TraceRecHdr hdr;

    Q9M_DbgInit();
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_TRACE_ONOFF);
    Q9M_PutU32(Q9DBG_A_SVC_D1, 1);
    Q9M_SysFQ9DbgImpl();

    // The outer call (Q$Fork, 0x03) makes another trap (Q$Load, 0x01) before it returns.
    Q9M_PutU32(Q9DBG_A_DISPATCH_CODE_LOW, 0x03);
    Q9M_DbgLogEntryImpl();
    checkU32("nested: depth after the outer entry = 1", Q9M_GetU32(Q9DBG_A_TRAP_DEPTH), 1);

    Q9M_PutU32(Q9DBG_A_DISPATCH_CODE_LOW, 0x01);
    Q9M_DbgLogEntryImpl();
    checkU32("nested: depth after the inner entry = 2", Q9M_GetU32(Q9DBG_A_TRAP_DEPTH), 2);

    Q9M_PutU32(Q9DBG_A_RET_CARRY, 0);
    Q9M_DbgLogReturnImpl();  // inner return: must concern Q$Load (0x01), not Q$Fork
    checkU32("nested: depth after the inner return = 1", Q9M_GetU32(Q9DBG_A_TRAP_DEPTH), 1);

    Q9M_PutU32(Q9DBG_A_RET_CARRY, 1);  // outer return with error
    Q9M_DbgLogReturnImpl();
    checkU32("nested: depth after the outer return = 0", Q9M_GetU32(Q9DBG_A_TRAP_DEPTH), 0);

    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_RING_READ);
    Q9M_PutU32(Q9DBG_A_SVC_D2, sizeof buf);
    Q9M_PutU32(Q9DBG_A_SVC_D3, Q9DBG_RING_TRACE);
    Q9M_PutU32(Q9DBG_A_SVC_A0, (Q9_u32)(unsigned long)buf);
    Q9M_SysFQ9DbgImpl();
    n = Q9M_GetU32(Q9DBG_A_SVC_OUT_D0);

    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("nested, record 1: entry Q$Fork (depth 0)", hdr.code, 0x03);
    checkInt("nested, record 1: depth 0", hdr.flags & Q9TRACE_FLAG_DEPTH_MASK, 0);
    Q9TraceDecodeHeader(buf + hdr.recLen, &hdr);
    {
        Q9_u32 off2 = hdr.recLen;
        Q9TraceDecodeHeader(buf + off2, &hdr);
        checkInt("nested, record 2: entry Q$Load (depth 1)", hdr.code, 0x01);
        checkInt("nested, record 2: depth 1", hdr.flags & Q9TRACE_FLAG_DEPTH_MASK, 1);
        off2 += hdr.recLen;
        Q9TraceDecodeHeader(buf + off2, &hdr);
        checkInt("nested, record 3: return Q$Load (depth 1)", hdr.code, 0x01);
        off2 += hdr.recLen;
        Q9TraceDecodeHeader(buf + off2, &hdr);
        checkInt("nested, record 4: return Q$Fork (depth 0)", hdr.code, 0x03);
        checkInt("nested, record 4: carry set (error case)", (hdr.flags & Q9TRACE_FLAG_CARRY) != 0, 1);
    }
    (void)n;
}

//-------------------------------------------------------------------------------------------------
// Function:     test_svc_mask_set_get
// Description:  Mask set and get round trip.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_svc_mask_set_get(void)
{
    Q9_u8 maskIn[32];
    Q9_u8 maskOut[32];
    int i;

    Q9M_DbgInit();
    memset(maskIn, 0, sizeof maskIn);
    Q9TraceMaskSet(maskIn, 0x50);

    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_MASK_SET);
    Q9M_PutU32(Q9DBG_A_SVC_A0, (Q9_u32)(unsigned long)maskIn);
    Q9M_SysFQ9DbgImpl();

    memset(maskOut, 0xAA, sizeof maskOut);
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_MASK_GET);
    Q9M_PutU32(Q9DBG_A_SVC_A0, (Q9_u32)(unsigned long)maskOut);
    Q9M_SysFQ9DbgImpl();

    for (i = 0; i < 32; i++) {
        if (maskIn[i] != maskOut[i]) {
            printf("[FAIL] mask set/get: byte %d differs (%d != %d)\n", i, maskIn[i], maskOut[i]);
            failures++;
        }
    }
    printf("[OK]   mask set/get: all 32 bytes match\n");
}

//-------------------------------------------------------------------------------------------------
// Function:     test_svc_filter_set
// Description:  Filter set sub function.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_svc_filter_set(void)
{
    int ok;
    Q9M_DbgInit();
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_FILTER_SET);
    Q9M_PutU32(Q9DBG_A_SVC_D1, Q9DBG_FILTER_PID);
    Q9M_PutU32(Q9DBG_A_SVC_D2, 7);
    ok = Q9M_SysFQ9DbgImpl();
    checkInt("Q$Q9Dbg filter set (PID): success", ok, 1);
    checkU32("Q$Q9Dbg filter set (PID): value stored", Q9M_GetU32(Q9DBG_A_FILT_PID), 7);

    Q9M_PutU32(Q9DBG_A_SVC_D1, 99);  // unknown filter kind
    ok = Q9M_SysFQ9DbgImpl();
    checkInt("Q$Q9Dbg filter set (unknown): failure", ok, 0);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_svc_ring_clear
// Description:  Ring clear sub function.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_svc_ring_clear(void)
{
    Q9M_DbgInit();
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_TRACE_ONOFF);
    Q9M_PutU32(Q9DBG_A_SVC_D1, 1);
    Q9M_SysFQ9DbgImpl();
    Q9M_PutU32(Q9DBG_A_DISPATCH_CODE_LOW, 0x03);
    Q9M_DbgLogEntryImpl();
    checkU32("before clearing: write counter > 0", Q9M_GetU32(Q9DBG_A_WRITTEN) > 0, 1);

    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_RING_CLEAR);
    Q9M_PutU32(Q9DBG_A_SVC_D3, Q9DBG_RING_TRACE);
    Q9M_SysFQ9DbgImpl();
    checkU32("after clearing: used = 0", Q9M_GetU32(Q9DBG_A_USED), 0);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_trace_fn_internal
// Description:  Internal function trace records.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_trace_fn_internal(void)
{
    Q9_u8 buf[64];
    Q9TraceRecHdr hdr;

    Q9M_DbgInit();
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_TRACE_ONOFF);
    Q9M_PutU32(Q9DBG_A_SVC_D1, 1);
    Q9M_SysFQ9DbgImpl();

    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_LEVEL_SET);
    Q9M_PutU32(Q9DBG_A_SVC_D1, 3);  // detail level 3: internal functions visible
    Q9M_PutU32(Q9DBG_A_SVC_D2, Q9DBG_OUT_RINGBUF);
    Q9M_SysFQ9DbgImpl();

    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_IFUNC_MASK);
    {
        Q9_u8 allOn[32];
        memset(allOn, 0xff, sizeof allOn);
        Q9M_PutU32(Q9DBG_A_SVC_A0, (Q9_u32)(unsigned long)allOn);
        Q9M_SysFQ9DbgImpl();
    }

    Q9M_DbgTraceFnEntry(42, 0, 0);
    Q9M_DbgTraceFnReturn(42);

    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_RING_READ);
    Q9M_PutU32(Q9DBG_A_SVC_D2, sizeof buf);
    Q9M_PutU32(Q9DBG_A_SVC_D3, Q9DBG_RING_TRACE);
    Q9M_PutU32(Q9DBG_A_SVC_A0, (Q9_u32)(unsigned long)buf);
    Q9M_SysFQ9DbgImpl();

    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("Q9M_TRACE_FN: internal entry, function id 42", hdr.recType == Q9TRACE_REC_INTERN_ENTRY && hdr.code == 42, 1);
    Q9TraceDecodeHeader(buf + hdr.recLen, &hdr);
    checkInt("Q9M_TRACE_FN: internal return, function id 42", hdr.recType == Q9TRACE_REC_INTERN_RETURN && hdr.code == 42, 1);
}

// Process id from the current descriptor, depth per process, Q$Q9Dbg ($7F) is never logged,
// tick from the tick counter.
//-------------------------------------------------------------------------------------------------
// Function:     test_pid_depthreset_selfskip
// Description:  Process id, per-process depth and self skip.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_pid_depthreset_selfskip(void)
{
    static unsigned char desc[0x400];
    Q9_u8 buf[256];
    Q9TraceRecHdr hdr;

    Q9M_DbgInit();
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_TRACE_ONOFF);
    Q9M_PutU32(Q9DBG_A_SVC_D1, 1);
    Q9M_SysFQ9DbgImpl();

    memset(desc, 0, sizeof desc);
    desc[0] = 0x00; desc[1] = 0x05;  // process id = 5 (big-endian)
    Q9M_PutU32(Q9DBG_A_CUR_PROC, (Q9_u32)(unsigned long)desc);
    Q9M_PutU32(Q9DBG_A_TICKS, 1234);

    // Depth per process (descriptor $3E0): into Q$ID ...
    Q9M_PutU32(Q9DBG_A_DISPATCH_CODE_LOW, 0x0C);  // Q$ID
    Q9M_DbgLogEntryImpl();
    checkInt("process depth after entry = 1", desc[0x3E0], 1);
    checkInt("callcode on the process stack", desc[0x3E1], 0x0C);

    // ... Q$Q9Dbg itself (nested) does not show ...
    Q9M_PutU32(Q9DBG_A_DISPATCH_CODE_LOW, 0x7F);
    Q9M_DbgLogEntryImpl();
    Q9M_PutU32(Q9DBG_A_RET_CARRY, 0);
    Q9M_DbgLogReturnImpl();
    Q9M_DbgLogReturnImpl();  // return from Q$ID
    checkInt("process depth after both returns = 0", desc[0x3E0], 0);
    checkU32("Q$Q9Dbg ($7F) is not logged: only 2 records", Q9M_GetU32(Q9DBG_A_WRITTEN), 2);

    // ... and Q$Sleep never returns through the hook: no depth.
    Q9M_PutU32(Q9DBG_A_DISPATCH_CODE_LOW, 0x0A);
    Q9M_DbgLogEntryImpl();
    checkInt("Q$Sleep does not raise the process depth", desc[0x3E0], 0);
    checkU32("Q$Sleep entry is logged", Q9M_GetU32(Q9DBG_A_WRITTEN), 3);

    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_RING_READ);
    Q9M_PutU32(Q9DBG_A_SVC_D1, 0);
    Q9M_PutU32(Q9DBG_A_SVC_D2, sizeof buf);
    Q9M_PutU32(Q9DBG_A_SVC_D3, Q9DBG_RING_TRACE);
    Q9M_PutU32(Q9DBG_A_SVC_A0, (Q9_u32)(unsigned long)buf);
    Q9M_SysFQ9DbgImpl();
    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("record 1: callcode Q$ID", hdr.code, 0x0C);
    checkInt("record 1: PID from the process id", hdr.pid, 5);
    checkU32("record 1: tick from the tick counter", hdr.tick, 1234);
    Q9TraceDecodeHeader(buf + hdr.recLen, &hdr);
    checkInt("record 2: return from Q$ID", hdr.code, 0x0C);
    checkInt("record 2: type return", hdr.recType, Q9TRACE_REC_RETURN);
    checkInt("record 2: PID", hdr.pid, 5);

    Q9M_PutU32(Q9DBG_A_CUR_PROC, 0);
    Q9M_PutU32(Q9DBG_A_TICKS, 0);
}

// Payload (registers + name) from detail level 2 on.
//-------------------------------------------------------------------------------------------------
// Function:     putBE32
// Description:  Writes a big-endian long.
// Parameter:    unsigned char *p
//               unsigned long v
// Return:       void
//-------------------------------------------------------------------------------------------------
static void putBE32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);  p[3] = (unsigned char)v;
}

//-------------------------------------------------------------------------------------------------
// Function:     readAll
// Description:  Reads the trace ring into buf.
// Parameter:    Q9_u8 *buf
//               Q9_u32 size
// Return:       void
//-------------------------------------------------------------------------------------------------
static void readAll(Q9_u8 *buf, Q9_u32 size)
{
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_RING_READ);
    Q9M_PutU32(Q9DBG_A_SVC_D2, size);
    Q9M_PutU32(Q9DBG_A_SVC_D3, Q9DBG_RING_TRACE);
    Q9M_PutU32(Q9DBG_A_SVC_A0, (Q9_u32)(unsigned long)buf);
    Q9M_SysFQ9DbgImpl();
}

//-------------------------------------------------------------------------------------------------
// Function:     test_payload_registers_and_name
// Description:  Registers and name as payload from detail level 2.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_payload_registers_and_name(void)
{
    unsigned char regs[20];
    static const char path[] = "/dd/CMDS/echo extra";
    Q9_u8 buf[256];
    Q9TraceRecHdr hdr;
    Q9_u32 pos;

    Q9M_DbgInit();
    Q9M_PutU32(Q9DBG_A_CUR_PROC, 0);
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_TRACE_ONOFF);
    Q9M_PutU32(Q9DBG_A_SVC_D1, 1);
    Q9M_SysFQ9DbgImpl();

    putBE32(regs + 0, 0x0000010dUL);  // D0
    putBE32(regs + 4, 0x00000042UL);  // D1
    putBE32(regs + 8, 0x00000007UL);  // D2
    g_testNamePtr = (unsigned long)path;  // A0 (64-bit host, see Q9DBG_SAVED_A0)
    putBE32(regs + 12, 0x1000UL);
    putBE32(regs + 16, 0xdeadbeefUL);  // A1
    Q9M_PutU32(Q9DBG_A_REGS, (Q9_u32)(unsigned long)regs);

    // Level 1 (default): no payload, the record stays 12 bytes
    Q9M_PutU32(Q9DBG_A_DISPATCH_CODE_LOW, 0x84);
    Q9M_DbgLogEntryImpl();
    Q9M_PutU32(Q9DBG_A_RET_CARRY, 0);
    Q9M_DbgLogReturnImpl();
    readAll(buf, sizeof buf);
    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("level 1: entry record without payload (12 bytes)", hdr.recLen, 12);

    // Level 2
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_FILTER_SET);
    Q9M_PutU32(Q9DBG_A_SVC_D1, Q9DBG_FILTER_DETAIL);
    Q9M_PutU32(Q9DBG_A_SVC_D2, 2);
    Q9M_SysFQ9DbgImpl();
    Q9M_DbgLogEntryImpl();
    Q9M_PutU32(Q9DBG_A_RET_CARRY, 0);
    Q9M_DbgLogReturnImpl();
    readAll(buf, sizeof buf);
    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("level 2: Q$Open entry has registers + name", hdr.recLen, 12 + 20 + 1 + 13);
    checkInt("level 2: D0 in the record", (buf[12] << 24 | buf[13] << 16 | buf[14] << 8 | buf[15]), 0x10d);
    checkInt("level 2: D1 in the record", buf[19], 0x42);
    checkInt("level 2: A1 in the record (byte 0)", buf[28], 0xde);
    checkInt("level 2: name length 13 (up to the blank)", buf[32], 13);
    checkInt("level 2: name starts with '/dd/CMDS/ec'", memcmp(buf + 33, "/dd/CMDS/ech", 12), 0);
    pos = hdr.recLen;
    Q9TraceDecodeHeader(buf + pos, &hdr);
    checkInt("level 2: return has registers only (32 bytes)", hdr.recLen, 12 + 20);

    // No register block -> no payload, no crash
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_RING_CLEAR);
    Q9M_PutU32(Q9DBG_A_SVC_D3, Q9DBG_RING_TRACE);
    Q9M_SysFQ9DbgImpl();
    Q9M_PutU32(Q9DBG_A_REGS, 0);
    Q9M_DbgLogEntryImpl();
    Q9M_PutU32(Q9DBG_A_RET_CARRY, 0);
    Q9M_DbgLogReturnImpl();
    readAll(buf, sizeof buf);
    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("level 2 without register block: 12 bytes", hdr.recLen, 12);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_path_filter_uses_saved_d0
// Description:  The path filter takes the path from the saved D0.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void test_path_filter_uses_saved_d0(void)
{
    unsigned char regs[20];
    Q9_u8 buf[64];
    Q9TraceRecHdr hdr;
    Q9_u32 n;

    Q9M_DbgInit();
    Q9M_PutU32(Q9DBG_A_CUR_PROC, 0);
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_TRACE_ONOFF);
    Q9M_PutU32(Q9DBG_A_SVC_D1, 1);
    Q9M_SysFQ9DbgImpl();
    Q9M_PutU32(Q9DBG_A_SVC_FN, Q9DBG_FN_FILTER_SET);
    Q9M_PutU32(Q9DBG_A_SVC_D1, Q9TRACE_FILTER_PATH);
    Q9M_PutU32(Q9DBG_A_SVC_D2, 3);
    Q9M_SysFQ9DbgImpl();

    putBE32(regs + 0, 3);  // D0.w = local path
    Q9M_PutU32(Q9DBG_A_REGS, (Q9_u32)(unsigned long)regs);
    checkU32("path filter test: D0.w is read as path 3",
             Q9M_DbgPath(Q9TRACE_REC_ENTRY, 0x89, 0, Q9M_GetU32(Q9DBG_A_REGS)), 3);
    checkU32("path filter test: filter value stored",
             Q9M_GetU32(Q9DBG_A_FILT_PATH), 3);
    Q9M_PutU32(Q9DBG_A_DISPATCH_CODE_LOW, 0x89);  // Q$Read
    Q9M_DbgLogEntryImpl();
    Q9M_PutU32(Q9DBG_A_RET_CARRY, 0);
    Q9M_DbgLogReturnImpl();

    putBE32(regs + 0, 4);
    Q9M_PutU32(Q9DBG_A_DISPATCH_CODE_LOW, 0x89);
    Q9M_DbgLogEntryImpl();
    Q9M_PutU32(Q9DBG_A_RET_CARRY, 0);
    Q9M_DbgLogReturnImpl();

    readAll(buf, sizeof buf);
    n = Q9M_GetU32(Q9DBG_A_SVC_OUT_D0);
    checkU32("path filter 3: only entry/return for the Q$Read path 3", n, 24);
    Q9TraceDecodeHeader(buf, &hdr);
    checkInt("path filter: first record is Q$Read", hdr.code, 0x89);
    Q9TraceDecodeHeader(buf + hdr.recLen, &hdr);
    checkInt("path filter: second record is a return", hdr.recType, Q9TRACE_REC_RETURN);
    Q9M_PutU32(Q9DBG_A_REGS, 0);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all tests.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    test_init_allocates_buffer();
    test_init_handles_alloc_failure_gracefully();
    test_svc_version();
    test_svc_trace_onoff_and_logging();
    test_nested_calls_depth_and_matching();
    test_svc_mask_set_get();
    test_svc_filter_set();
    test_svc_ring_clear();
    test_trace_fn_internal();
    test_pid_depthreset_selfskip();
    test_payload_registers_and_name();
    test_path_filter_uses_saved_d0();

    if (failures == 0) {
        printf("\nALL TESTS OK\n");
        return 0;
    }
    printf("\n%d FAILURES\n", failures);
    return 1;
}
