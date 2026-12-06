//-------------------------------------------------------------------------------------------------
// File:         q9m68k_trace.c
//
// Description:  Record format and filter logic of the service trace for kernel_68k
//               (compatibility adapter delegating to kernel_common/q9k_trace).
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-12-06| 0.11| Delegate trace wire format and filter logic to kernel_common/q9k_trace   | isa
//---------+-----+--------------------------------------------------------------------------+------

#include "q9m68k_trace.h"
#include "q9k_trace.h"

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_TraceFilterToCommon / Q9M_TraceFilterFromCommon
// Description:  Converts between the 68k Q9TraceFilter struct and Q9K_TraceFilter.
// Parameter:    const Q9TraceFilter *src / Q9K_TraceFilter *dst
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_TraceFilterToCommon(const Q9TraceFilter *src, Q9K_TraceFilter *dst)
{
    unsigned i;
    for (i = 0; i < Q9TRACE_MASK_BYTES; i++) {
        dst->syscall_mask[i] = src->syscallMask[i];
        dst->internal_mask[i] = src->internalMask[i];
    }
    dst->pid = (uint16_t)src->pid;
    dst->user = (uint16_t)src->user;
    dst->path = (uint16_t)src->path;
    dst->file_id = (uint32_t)src->fileId;
    dst->error_only = src->errorOnly;
    dst->detail = src->detail;
}

static void Q9M_TraceFilterFromCommon(Q9TraceFilter *dst, const Q9K_TraceFilter *src)
{
    unsigned i;
    for (i = 0; i < Q9TRACE_MASK_BYTES; i++) {
        dst->syscallMask[i] = src->syscall_mask[i];
        dst->internalMask[i] = src->internal_mask[i];
    }
    dst->pid = (Q9_u16)src->pid;
    dst->user = (Q9_u16)src->user;
    dst->path = (Q9_u16)src->path;
    dst->fileId = (Q9_u32)src->file_id;
    dst->errorOnly = src->error_only;
    dst->detail = src->detail;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9TraceFilterInit
// Description:  Default filter: all syscalls on, internal functions off, no pid/user/path/file
//               filter, detail level 1.
// Parameter:    Q9TraceFilter *f                 filter
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9TraceFilterInit(Q9TraceFilter *f)
{
    Q9K_TraceFilter kf;

    if (f == 0)
        return;
    q9k_trace_filter_init(&kf);
    Q9M_TraceFilterFromCommon(f, &kf);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9TraceMaskSet / Q9TraceMaskClear / Q9TraceMaskTest
// Description:  Set, clear and test the bit of a code in a 32-byte mask.
// Parameter:    mask                             mask
//               unsigned code                    callcode or function id
// Return:       void / int (1 if set)
//-------------------------------------------------------------------------------------------------
void Q9TraceMaskSet(Q9_u8 mask[Q9TRACE_MASK_BYTES], unsigned code)
{
    q9k_trace_mask_set(mask, (uint32_t)code);
}

void Q9TraceMaskClear(Q9_u8 mask[Q9TRACE_MASK_BYTES], unsigned code)
{
    q9k_trace_mask_clear(mask, (uint32_t)code);
}

int Q9TraceMaskTest(const Q9_u8 mask[Q9TRACE_MASK_BYTES], unsigned code)
{
    return q9k_trace_mask_test(mask, (uint32_t)code) ? 1 : 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9TraceShouldLog
// Description:  Filter decision via kernel_common/q9k_trace_should_log.
// Parameter:    const Q9TraceFilter *f           filter
//               const Q9TraceEvent *ev           event
// Return:       int                              1 = store, 0 = drop
//-------------------------------------------------------------------------------------------------
int Q9TraceShouldLog(const Q9TraceFilter *f, const Q9TraceEvent *ev)
{
    Q9K_TraceFilter kf;
    Q9K_TraceEvent kev;

    if (f == 0 || ev == 0)
        return 0;
    Q9M_TraceFilterToCommon(f, &kf);
    kev.rec_type = ev->recType;
    kev.code = ev->code;
    kev.pid = (uint16_t)ev->pid;
    kev.user = (uint16_t)ev->user;
    kev.path = (uint16_t)ev->path;
    kev.file_id = (uint32_t)ev->fileId;
    kev.is_return = ev->isReturn;
    kev.carry_set = ev->carrySet;
    return q9k_trace_should_log(&kf, &kev) ? 1 : 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9TraceBuildRecord
// Description:  Builds an entry/return or internal entry/return record via q9k_trace_build_record.
// Parameter:    Q9_u8 *out                       target (at least Q9TRACE_MAX_REC bytes)
//               Q9_u8 recType, code              record type, callcode/function id
//               unsigned depth                   nesting depth
//               int carrySet                     carry at return
//               Q9_u16 pid, Q9_u32 tick, Q9_u16 fineTime   head fields
//               const Q9_u8 *payload, Q9_u32 payloadLen     payload
// Return:       Q9_u32                           record length, 0 for an invalid type
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9TraceBuildRecord(Q9_u8 *out, Q9_u8 recType, Q9_u8 code,
                           unsigned depth, int carrySet,
                           Q9_u16 pid, Q9_u32 tick, Q9_u16 fineTime,
                           const Q9_u8 *payload, Q9_u32 payloadLen)
{
    return (Q9_u32)q9k_trace_build_record(out, recType, code,
                                          (uint32_t)depth, carrySet,
                                          (uint16_t)pid, (uint32_t)tick,
                                          (uint16_t)fineTime,
                                          payload, (uint32_t)payloadLen);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9TraceBuildLostRecord / Q9TraceBuildProcInfoRecord / Q9TraceBuildTimeBaseRecord
// Description:  Control record builders delegating to kernel_common/q9k_trace.
// Parameter:    Q9_u8 *out                       target
//               ...                              head fields and payload value
// Return:       Q9_u32                           record length
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9TraceBuildLostRecord(Q9_u8 *out, Q9_u16 pid, Q9_u32 tick,
                               Q9_u16 fineTime, Q9_u32 lostCount)
{
    return (Q9_u32)q9k_trace_build_lost_record(out, (uint16_t)pid, (uint32_t)tick,
                                               (uint16_t)fineTime, (uint32_t)lostCount);
}

Q9_u32 Q9TraceBuildProcInfoRecord(Q9_u8 *out, Q9_u16 pid, Q9_u32 tick,
                                   Q9_u16 fineTime, Q9_u16 user)
{
    return (Q9_u32)q9k_trace_build_procinfo_record(out, (uint16_t)pid, (uint32_t)tick,
                                                   (uint16_t)fineTime, (uint16_t)user);
}

Q9_u32 Q9TraceBuildTimeBaseRecord(Q9_u8 *out, Q9_u32 tick, Q9_u16 fineTime,
                                   Q9_u32 timeRaw)
{
    return (Q9_u32)q9k_trace_build_timebase_record(out, (uint32_t)tick,
                                                   (uint16_t)fineTime, (uint32_t)timeRaw);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9TraceDecodeHeader
// Description:  Splits the 12-byte head of a record into its fields via q9k_trace_decode_header.
// Parameter:    const Q9_u8 *rec                 record
//               Q9TraceRecHdr *hdr               receives the fields
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9TraceDecodeHeader(const Q9_u8 *rec, Q9TraceRecHdr *hdr)
{
    Q9K_TraceRecHdr kh;

    if (rec == 0 || hdr == 0)
        return;
    if (q9k_trace_decode_header(rec, &kh)) {
        hdr->recType = kh.rec_type;
        hdr->recLen = kh.rec_len;
        hdr->code = kh.code;
        hdr->flags = kh.flags;
        hdr->pid = (Q9_u16)kh.pid;
        hdr->tick = (Q9_u32)kh.tick;
        hdr->fineTime = (Q9_u16)kh.fine_time;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9TraceLostRecordFormatter
// Description:  Marker formatter for the ring buffer (Q9RingBufLostFmt): a records-lost record.
// Parameter:    Q9_u8 *out                       target
//               Q9_u32 lostCount                 records lost
// Return:       Q9_u32                           record length (16)
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9TraceLostRecordFormatter(Q9_u8 *out, Q9_u32 lostCount)
{
    return (Q9_u32)q9k_trace_lost_formatter(out, (uint32_t)lostCount, 0);
}
