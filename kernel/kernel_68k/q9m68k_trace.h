//-------------------------------------------------------------------------------------------------
// File:         q9m68k_trace.h
//
// Description:  Record format and filter logic of the service trace. Plain C, host-testable;
//               uses q9m68k_ringbuf.c as storage and knows no kernel addresses (tick count and
//               process id are passed in by the caller).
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
//
// Record head (12 bytes, then n bytes payload), big endian, 2-byte aligned:
//   +0  1  record type
//   +1  1  record length in bytes (head included)
//   +2  1  callcode or function id
//   +3  1  bits 0-3 depth, bit 4 carry (return), bit 5 truncated
//   +4  2  process id
//   +6  4  ticks since boot
//   +10 2  fine time within the tick
//   +12 n  payload, by record type

#ifndef Q9TRACE_H
#define Q9TRACE_H

#include "q9m68k_ringbuf.h"

#define Q9TRACE_HDR_LEN 12

// Record types
#define Q9TRACE_REC_ENTRY         1
#define Q9TRACE_REC_RETURN        2
#define Q9TRACE_REC_INTERN_ENTRY  3
#define Q9TRACE_REC_INTERN_RETURN 4
#define Q9TRACE_REC_LOST          5
#define Q9TRACE_REC_PROCINFO      6
#define Q9TRACE_REC_TIMEBASE      7

// Flag byte (+3)
#define Q9TRACE_FLAG_DEPTH_MASK 0x0f  // bits 0-3
#define Q9TRACE_FLAG_CARRY      0x10  // bit 4
#define Q9TRACE_FLAG_TRUNC      0x20  // bit 5

// Names and paths are cut to 15 characters; a record fits a byte length field easily.
#define Q9TRACE_MAX_NAME 15
#define Q9TRACE_MAX_REC  64

// Filter kinds (function 4 of Q$Q9Dbg, D1) and field selectors here.
#define Q9TRACE_FILTER_PID       1
#define Q9TRACE_FILTER_USER      2
#define Q9TRACE_FILTER_PATH      3
#define Q9TRACE_FILTER_FILEID    4
#define Q9TRACE_FILTER_ERRORONLY 5
#define Q9TRACE_FILTER_DETAIL    6

// Syscall mask: one bit per callcode, 32 bytes. Bit N is in byte N/8, least significant bit
// first; always use Q9TraceMaskTest/Clear/Set instead of computing the bit.
#define Q9TRACE_MASK_BYTES 32

typedef struct Q9TraceFilter {
    Q9_u8 syscallMask[Q9TRACE_MASK_BYTES];
    Q9_u8 internalMask[Q9TRACE_MASK_BYTES]; // function ids, same form
    Q9_u16 pid;        // 0 = all
    Q9_u16 user;       // group.user packed (high = group, low = user), 0 = all
    Q9_u16 path;       // process path number, $FFFF = no filter
    Q9_u32 fileId;     // file id (device + sector), 0 = no filter. Only stored and compared:
                       // nothing fills it from an open record yet.
    Q9_u8  errorOnly;  // 0/1
    Q9_u8  detail;     // 1..3
} Q9TraceFilter;

// Input of the filter decision. code is the callcode for types 1/2 and the function id for
// 3/4; isReturn/carrySet only matter for "errors only".
typedef struct Q9TraceEvent {
    Q9_u8  recType;    // Q9TRACE_REC_*
    Q9_u8  code;
    Q9_u16 pid;
    Q9_u16 user;
    Q9_u16 path;       // $FFFF = no path number known
    Q9_u32 fileId;     // 0 = no file id known
    int    isReturn;
    int    carrySet;
} Q9TraceEvent;

// Head of a record, decoded (host tests and the host decoder).
typedef struct Q9TraceRecHdr {
    Q9_u8  recType;
    Q9_u8  recLen;
    Q9_u8  code;
    Q9_u8  flags;
    Q9_u16 pid;
    Q9_u32 tick;
    Q9_u16 fineTime;
} Q9TraceRecHdr;

void Q9TraceFilterInit(Q9TraceFilter *f);
void Q9TraceMaskSet(Q9_u8 mask[Q9TRACE_MASK_BYTES], unsigned code);
void Q9TraceMaskClear(Q9_u8 mask[Q9TRACE_MASK_BYTES], unsigned code);
int  Q9TraceMaskTest(const Q9_u8 mask[Q9TRACE_MASK_BYTES], unsigned code);
int Q9TraceShouldLog(const Q9TraceFilter *f, const Q9TraceEvent *ev);
Q9_u32 Q9TraceBuildRecord(Q9_u8 *out, Q9_u8 recType, Q9_u8 code,
                           unsigned depth, int carrySet,
                           Q9_u16 pid, Q9_u32 tick, Q9_u16 fineTime,
                           const Q9_u8 *payload, Q9_u32 payloadLen);
Q9_u32 Q9TraceBuildLostRecord(Q9_u8 *out, Q9_u16 pid, Q9_u32 tick,
                               Q9_u16 fineTime, Q9_u32 lostCount);
Q9_u32 Q9TraceBuildProcInfoRecord(Q9_u8 *out, Q9_u16 pid, Q9_u32 tick,
                                   Q9_u16 fineTime, Q9_u16 user);
Q9_u32 Q9TraceBuildTimeBaseRecord(Q9_u8 *out, Q9_u32 tick, Q9_u16 fineTime,
                                   Q9_u32 timeRaw);
void Q9TraceDecodeHeader(const Q9_u8 *rec, Q9TraceRecHdr *hdr);
Q9_u32 Q9TraceLostRecordFormatter(Q9_u8 *out, Q9_u32 lostCount);

#endif // Q9TRACE_H
