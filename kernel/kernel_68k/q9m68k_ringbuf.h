//-------------------------------------------------------------------------------------------------
// File:         q9m68k_ringbuf.h
//
// Description:  Record-oriented ring buffer as a general building block: records of variable
//               length with a length field (never half records), mode overwrite (keep the
//               newest) or halt when full (keep the oldest), counters of written and lost
//               records. Plain C without kernel dependencies (host-testable); the buffer memory
//               belongs to the caller.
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
// Overwrite: when a new record does not fit, old records at the read head are dropped and the
// read offset moves with them, so a reader never sees overwritten data. If a formatter is set,
// a marker record ("n records lost") is placed right before the new read head, so a reader sees
// it first. Without a formatter only the counter is kept.

#ifndef Q9RINGBUF_H
#define Q9RINGBUF_H

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

#define Q9RB_MODE_OVERWRITE 0  // full: oldest records are dropped, the read offset moves on
#define Q9RB_MODE_HALT      1  // full: new records are dropped, the start is kept

// Upper bound for a marker record (trace: 12-byte head + 4 bytes = 16, with room to spare).
#define Q9RINGBUF_LOSTMARKER_MAX 24

// Formats a marker record for lostCount lost records into out (at least
// Q9RINGBUF_LOSTMARKER_MAX bytes) and returns its length. The length must not depend on
// lostCount: Q9RingBufWrite reserves the room before the final call.
typedef Q9_u32 (*Q9RingBufLostFmt)(Q9_u8 *out, Q9_u32 lostCount);

// Description block. id and name identify the instance (trace = 0); this module never compares
// them.
typedef struct Q9RingBuf {
    Q9_u8  *data;        // buffer memory, from the caller
    Q9_u32  size;         // size in bytes
    Q9_u32  writeOff;     // next write offset, 0..size-1
    Q9_u32  readOff;      // oldest readable offset, 0..size-1
    Q9_u32  used;         // bytes in use (writeOff - readOff modulo size)
    Q9_u32  writtenCount; // records written in total (real records only)
    Q9_u32  lostCount;    // records lost in total (overwritten or dropped)
    Q9RingBufLostFmt lostFmt; // optional marker formatter, 0 = counter only
    Q9_u8   mode;         // Q9RB_MODE_OVERWRITE or Q9RB_MODE_HALT
    Q9_u8   id;           // buffer number (trace = 0)
    char    name[16];     // display name, e.g. "trace": 15 characters + NUL
} Q9RingBuf;

// Byte offset of the length field inside a record (+0 is the record type in the trace format).
#define Q9RINGBUF_LENOFF 1

void Q9RingBufInit(Q9RingBuf *rb, Q9_u8 *data, Q9_u32 size,
                    Q9_u8 id, const char *name, Q9_u8 mode);
void Q9RingBufSetLostFormatter(Q9RingBuf *rb, Q9RingBufLostFmt fmt);
int Q9RingBufWrite(Q9RingBuf *rb, const Q9_u8 *rec, Q9_u32 recLen);
Q9_u32 Q9RingBufRead(Q9RingBuf *rb, Q9_u8 *dst, Q9_u32 maxBytes,
                      Q9_u32 *lostOut);
void Q9RingBufClear(Q9RingBuf *rb);

#endif // Q9RINGBUF_H
