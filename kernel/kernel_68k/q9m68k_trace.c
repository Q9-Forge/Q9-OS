//-------------------------------------------------------------------------------------------------
// File:         q9m68k_trace.c
//
// Description:  Record format and filter logic of the service trace (see q9m68k_trace.h).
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

#include "q9m68k_trace.h"

//-------------------------------------------------------------------------------------------------
// Function:     Q9TraceFilterInit
// Description:  Default filter: all syscalls on, internal functions off, no pid/user/path/file
//               filter, detail level 1.
// Parameter:    Q9TraceFilter *f                 filter
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9TraceFilterInit(Q9TraceFilter *f)
{
    unsigned i;
    for (i = 0; i < Q9TRACE_MASK_BYTES; i++) {
        f->syscallMask[i] = 0xff;
        f->internalMask[i] = 0x00;
    }
    f->pid = 0;
    f->user = 0;
    f->path = 0xffff;
    f->fileId = 0;
    f->errorOnly = 0;
    f->detail = 1;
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
    mask[code >> 3] = (Q9_u8)(mask[code >> 3] | (1u << (code & 7)));
}

void Q9TraceMaskClear(Q9_u8 mask[Q9TRACE_MASK_BYTES], unsigned code)
{
    mask[code >> 3] = (Q9_u8)(mask[code >> 3] & ~(1u << (code & 7)));
}

int Q9TraceMaskTest(const Q9_u8 mask[Q9TRACE_MASK_BYTES], unsigned code)
{
    return (mask[code >> 3] & (1u << (code & 7))) != 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9TraceShouldLog
// Description:  Filter decision, made before a record is stored. Internal functions need detail
//               level 3. "Errors only" drops return records without carry here; keeping the
//               matching entry record or dropping it with its return is up to the caller (only
//               it knows the outcome), so entry records are never dropped here.
// Parameter:    const Q9TraceFilter *f           filter
//               const Q9TraceEvent *ev           event
// Return:       int                              1 = store, 0 = drop
//-------------------------------------------------------------------------------------------------
int Q9TraceShouldLog(const Q9TraceFilter *f, const Q9TraceEvent *ev)
{
    int isIntern = (ev->recType == Q9TRACE_REC_INTERN_ENTRY ||
                    ev->recType == Q9TRACE_REC_INTERN_RETURN);

    if (isIntern && f->detail < 3)
        return 0;

    if (isIntern) {
        if (!Q9TraceMaskTest(f->internalMask, ev->code))
            return 0;
    } else {
        if (!Q9TraceMaskTest(f->syscallMask, ev->code))
            return 0;
    }

    if (f->pid != 0 && f->pid != ev->pid)
        return 0;

    if (f->user != 0 && f->user != ev->user)
        return 0;

    if (f->path != 0xffff && ev->path != 0xffff && f->path != ev->path)
        return 0;

    if (f->fileId != 0 && ev->fileId != 0 && f->fileId != ev->fileId)
        return 0;

    if (f->errorOnly) {
        if ((ev->recType == Q9TRACE_REC_RETURN ||
             ev->recType == Q9TRACE_REC_INTERN_RETURN) && !ev->carrySet)
            return 0;
    }

    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     PutHeader
// Description:  Writes the 12-byte record head.
// Parameter:    Q9_u8 *out                       target
//               ...                              head fields
// Return:       Q9_u32                           head length
//-------------------------------------------------------------------------------------------------
static Q9_u32 PutHeader(Q9_u8 *out, Q9_u8 recType, Q9_u8 recLen, Q9_u8 code,
                        Q9_u8 flags, Q9_u16 pid, Q9_u32 tick, Q9_u16 fineTime)
{
    out[0] = recType;
    out[1] = recLen;
    out[2] = code;
    out[3] = flags;
    out[4] = (Q9_u8)(pid >> 8);
    out[5] = (Q9_u8)(pid & 0xff);
    out[6] = (Q9_u8)(tick >> 24);
    out[7] = (Q9_u8)(tick >> 16);
    out[8] = (Q9_u8)(tick >> 8);
    out[9] = (Q9_u8)(tick & 0xff);
    out[10] = (Q9_u8)(fineTime >> 8);
    out[11] = (Q9_u8)(fineTime & 0xff);
    return Q9TRACE_HDR_LEN;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9TraceBuildRecord
// Description:  Builds an entry/return or internal entry/return record with an already coded
//               payload; longer payloads are cut to Q9TRACE_MAX_REC and flagged truncated.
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
    Q9_u8 flags;
    Q9_u32 maxPayload;
    Q9_u32 i;

    if (recType != Q9TRACE_REC_ENTRY && recType != Q9TRACE_REC_RETURN &&
        recType != Q9TRACE_REC_INTERN_ENTRY && recType != Q9TRACE_REC_INTERN_RETURN)
        return 0;

    flags = (Q9_u8)(depth & Q9TRACE_FLAG_DEPTH_MASK);
    if (carrySet)
        flags = (Q9_u8)(flags | Q9TRACE_FLAG_CARRY);

    maxPayload = Q9TRACE_MAX_REC - Q9TRACE_HDR_LEN;
    if (payloadLen > maxPayload) {
        payloadLen = maxPayload;
        flags = (Q9_u8)(flags | Q9TRACE_FLAG_TRUNC);
    }

    PutHeader(out, recType, (Q9_u8)(Q9TRACE_HDR_LEN + payloadLen), code,
              flags, pid, tick, fineTime);

    for (i = 0; i < payloadLen; i++)
        out[Q9TRACE_HDR_LEN + i] = payload[i];

    return Q9TRACE_HDR_LEN + payloadLen;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9TraceBuildLostRecord / Q9TraceBuildProcInfoRecord / Q9TraceBuildTimeBaseRecord
// Description:  Record types 5 (records lost: 4-byte count), 6 (process info: 2-byte user) and
//               7 (time base: 4-byte raw date/time; tick and fine time of the head are the
//               reference pair for the decoder).
// Parameter:    Q9_u8 *out                       target
//               ...                              head fields and payload value
// Return:       Q9_u32                           record length
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9TraceBuildLostRecord(Q9_u8 *out, Q9_u16 pid, Q9_u32 tick,
                               Q9_u16 fineTime, Q9_u32 lostCount)
{
    PutHeader(out, Q9TRACE_REC_LOST, Q9TRACE_HDR_LEN + 4, 0, 0, pid, tick, fineTime);
    out[Q9TRACE_HDR_LEN + 0] = (Q9_u8)(lostCount >> 24);
    out[Q9TRACE_HDR_LEN + 1] = (Q9_u8)(lostCount >> 16);
    out[Q9TRACE_HDR_LEN + 2] = (Q9_u8)(lostCount >> 8);
    out[Q9TRACE_HDR_LEN + 3] = (Q9_u8)(lostCount & 0xff);
    return Q9TRACE_HDR_LEN + 4;
}

Q9_u32 Q9TraceBuildProcInfoRecord(Q9_u8 *out, Q9_u16 pid, Q9_u32 tick,
                                   Q9_u16 fineTime, Q9_u16 user)
{
    PutHeader(out, Q9TRACE_REC_PROCINFO, Q9TRACE_HDR_LEN + 2, 0, 0, pid, tick, fineTime);
    out[Q9TRACE_HDR_LEN + 0] = (Q9_u8)(user >> 8);
    out[Q9TRACE_HDR_LEN + 1] = (Q9_u8)(user & 0xff);
    return Q9TRACE_HDR_LEN + 2;
}

Q9_u32 Q9TraceBuildTimeBaseRecord(Q9_u8 *out, Q9_u32 tick, Q9_u16 fineTime,
                                   Q9_u32 timeRaw)
{
    PutHeader(out, Q9TRACE_REC_TIMEBASE, Q9TRACE_HDR_LEN + 4, 0, 0, 0, tick, fineTime);
    out[Q9TRACE_HDR_LEN + 0] = (Q9_u8)(timeRaw >> 24);
    out[Q9TRACE_HDR_LEN + 1] = (Q9_u8)(timeRaw >> 16);
    out[Q9TRACE_HDR_LEN + 2] = (Q9_u8)(timeRaw >> 8);
    out[Q9TRACE_HDR_LEN + 3] = (Q9_u8)(timeRaw & 0xff);
    return Q9TRACE_HDR_LEN + 4;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9TraceDecodeHeader
// Description:  Splits the 12-byte head of a record into its fields.
// Parameter:    const Q9_u8 *rec                 record
//               Q9TraceRecHdr *hdr               receives the fields
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9TraceDecodeHeader(const Q9_u8 *rec, Q9TraceRecHdr *hdr)
{
    hdr->recType = rec[0];
    hdr->recLen = rec[1];
    hdr->code = rec[2];
    hdr->flags = rec[3];
    hdr->pid = (Q9_u16)(((Q9_u16)rec[4] << 8) | rec[5]);
    hdr->tick = ((Q9_u32)rec[6] << 24) | ((Q9_u32)rec[7] << 16) |
                ((Q9_u32)rec[8] << 8) | (Q9_u32)rec[9];
    hdr->fineTime = (Q9_u16)(((Q9_u16)rec[10] << 8) | rec[11]);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9TraceLostRecordFormatter
// Description:  Marker formatter for the ring buffer (Q9RingBufLostFmt): a records-lost record.
//               Process id and ticks are not known at this level and are 0; type and position
//               mark it well enough. The length is always 16, independent of the count.
// Parameter:    Q9_u8 *out                       target
//               Q9_u32 lostCount                 records lost
// Return:       Q9_u32                           record length (16)
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9TraceLostRecordFormatter(Q9_u8 *out, Q9_u32 lostCount)
{
    return Q9TraceBuildLostRecord(out, 0, 0, 0, lostCount);
}
