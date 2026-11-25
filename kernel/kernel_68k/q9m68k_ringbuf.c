//-------------------------------------------------------------------------------------------------
// File:         q9m68k_ringbuf.c
//
// Description:  Record-oriented ring buffer (see q9m68k_ringbuf.h).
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

#include "q9m68k_ringbuf.h"

//-------------------------------------------------------------------------------------------------
// Function:     Q9RingBufInit
// Description:  Sets up a ring buffer on caller memory (no allocation); no marker formatter.
// Parameter:    Q9RingBuf *rb                    description block
//               Q9_u8 *data, Q9_u32 size         buffer memory
//               Q9_u8 id                         buffer number
//               const char *name                 display name
//               Q9_u8 mode                       Q9RB_MODE_*
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9RingBufInit(Q9RingBuf *rb, Q9_u8 *data, Q9_u32 size,
                    Q9_u8 id, const char *name, Q9_u8 mode)
{
    Q9_u32 i;

    rb->data = data;
    rb->size = size;
    rb->writeOff = 0;
    rb->readOff = 0;
    rb->used = 0;
    rb->writtenCount = 0;
    rb->lostCount = 0;
    rb->lostFmt = 0;
    rb->mode = mode;
    rb->id = id;

    for (i = 0; i < sizeof(rb->name) - 1 && name[i] != '\0'; i++)
        rb->name[i] = name[i];
    rb->name[i] = '\0';
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9RingBufSetLostFormatter
// Description:  Sets the marker formatter (separate from init, so an instance without its own
//               record format simply leaves it out).
// Parameter:    Q9RingBuf *rb                    description block
//               Q9RingBufLostFmt fmt             formatter, 0 = none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9RingBufSetLostFormatter(Q9RingBuf *rb, Q9RingBufLostFmt fmt)
{
    rb->lostFmt = fmt;
}

//-------------------------------------------------------------------------------------------------
// Function:     RecLenAt / CopyIn
// Description:  Length of the record that starts at off; copy bytes in at off (both circular).
// Parameter:    const Q9RingBuf *rb / Q9RingBuf *rb   description block
//               Q9_u32 off                       offset
//               const Q9_u8 *src, Q9_u32 len     data (CopyIn)
// Return:       Q9_u32 record length / void
//-------------------------------------------------------------------------------------------------
static Q9_u32 RecLenAt(const Q9RingBuf *rb, Q9_u32 off)
{
    Q9_u32 lenOff = off + Q9RINGBUF_LENOFF;
    if (lenOff >= rb->size)
        lenOff -= rb->size;
    return (Q9_u32)rb->data[lenOff];
}

static void CopyIn(Q9RingBuf *rb, Q9_u32 off, const Q9_u8 *src, Q9_u32 len)
{
    Q9_u32 i;
    for (i = 0; i < len; i++) {
        Q9_u32 at = off + i;
        if (at >= rb->size)
            at -= rb->size;
        rb->data[at] = src[i];
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9RingBufWrite
// Description:  Writes one record (recLen includes the length field already coded by the
//               caller; this module copies bytes only). In overwrite mode old records are
//               dropped at the read head until the record and a marker fit; each counts as
//               lost. The marker takes the last bytes of the freed span, directly before the new
//               read head, which is moved back onto it: written at the read head itself it would
//               destroy the oldest surviving record. The marker does not count as written.
// Parameter:    Q9RingBuf *rb                    description block
//               const Q9_u8 *rec                 record
//               Q9_u32 recLen                    full record length
// Return:       int                              1 = written, 0 = dropped (halt mode and full,
//                                                or recLen > size)
//-------------------------------------------------------------------------------------------------
int Q9RingBufWrite(Q9RingBuf *rb, const Q9_u8 *rec, Q9_u32 recLen)
{
    Q9_u32 free;
    Q9_u32 lostThisOp = 0;
    Q9_u32 markerLen = 0;
    Q9_u8 markerBuf[Q9RINGBUF_LOSTMARKER_MAX];

    if (recLen == 0 || recLen > rb->size)
        return 0;

    free = rb->size - rb->used;

    if (recLen > free) {
        if (rb->mode == Q9RB_MODE_HALT) {
            rb->lostCount++;
            return 0;
        }
        // The marker length does not depend on the count, so it is measured once here; the
        // real count is written at the end.
        if (rb->lostFmt != 0) {
            markerLen = rb->lostFmt(markerBuf, 0);
            if (markerLen > rb->size)
                markerLen = 0;      // buffer too small for any marker: counter only
        }

        while (recLen + markerLen > free) {
            Q9_u32 oldLen = RecLenAt(rb, rb->readOff);
            if (oldLen == 0 || oldLen > rb->used) {
                // Broken state (should never happen): empty the buffer instead of looping.
                rb->readOff = rb->writeOff;
                rb->used = 0;
                free = rb->size;
                break;
            }
            rb->readOff += oldLen;
            if (rb->readOff >= rb->size)
                rb->readOff -= rb->size;
            rb->used -= oldLen;
            free += oldLen;
            rb->lostCount++;
            lostThisOp++;
        }

        if (lostThisOp > 0 && rb->lostFmt != 0 && markerLen > 0) {
            Q9_u32 finalLen = rb->lostFmt(markerBuf, lostThisOp);
            Q9_u32 markerPos = rb->readOff + rb->size - markerLen;
            if (markerPos >= rb->size)
                markerPos -= rb->size;

            CopyIn(rb, markerPos, markerBuf, finalLen);
            rb->readOff = markerPos;
            rb->used += finalLen;
            free -= finalLen;
        }
    }

    CopyIn(rb, rb->writeOff, rec, recLen);
    rb->writeOff += recLen;
    if (rb->writeOff >= rb->size)
        rb->writeOff -= rb->size;
    rb->used += recLen;
    rb->writtenCount++;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9RingBufRead
// Description:  Copies whole records from the read offset, up to maxBytes, and moves the read
//               offset by exactly those records.
// Parameter:    Q9RingBuf *rb                    description block
//               Q9_u8 *dst                       target
//               Q9_u32 maxBytes                  target size
//               Q9_u32 *lostOut                  optional: receives the lost counter
// Return:       Q9_u32                           bytes copied
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9RingBufRead(Q9RingBuf *rb, Q9_u8 *dst, Q9_u32 maxBytes,
                      Q9_u32 *lostOut)
{
    Q9_u32 copied = 0;
    Q9_u32 off = rb->readOff;
    Q9_u32 remaining = rb->used;

    if (lostOut != 0)
        *lostOut = rb->lostCount;

    while (remaining > 0) {
        Q9_u32 recLen = RecLenAt(rb, off);
        Q9_u32 i;

        if (recLen == 0 || recLen > remaining)
            break;              // broken state: stop rather than return garbage
        if (copied + recLen > maxBytes)
            break;              // the next record does not fit as a whole

        for (i = 0; i < recLen; i++) {
            Q9_u32 src = off + i;
            if (src >= rb->size)
                src -= rb->size;
            dst[copied + i] = rb->data[src];
        }
        copied += recLen;
        off += recLen;
        if (off >= rb->size)
            off -= rb->size;
        remaining -= recLen;
    }

    rb->readOff = off;
    rb->used = remaining;
    return copied;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9RingBufClear
// Description:  Drops the content; the counters stay (records written is a running total).
// Parameter:    Q9RingBuf *rb                    description block
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9RingBufClear(Q9RingBuf *rb)
{
    rb->writeOff = 0;
    rb->readOff = 0;
    rb->used = 0;
}
