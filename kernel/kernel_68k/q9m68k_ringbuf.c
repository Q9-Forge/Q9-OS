//-------------------------------------------------------------------------------------------------
// File:         q9m68k_ringbuf.c
//
// Description:  Record-oriented ring buffer for kernel_68k (compatibility adapter delegating to
//               kernel_common/q9k_ringbuf).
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
// 26-12-06| 0.11| Delegate ring buffer operations to kernel_common/q9k_ringbuf             | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9m68k_ringbuf.h"
#include "q9k_ringbuf.h"

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_RingBufLostBridge
// Description:  Adapts Q9RingBufLostFmt (Q9_u32) to Q9K_RingBufLostFmt (uint32_t).
// Parameter:    uint8_t *out                     marker output buffer
//               uint32_t lost_count              dropped records
//               void *ctx                        pointer to Q9RingBuf
// Return:       uint32_t                         formatted marker length
//-------------------------------------------------------------------------------------------------
static uint32_t Q9M_RingBufLostBridge(uint8_t *out, uint32_t lost_count, void *ctx)
{
    const Q9RingBuf *rb = (const Q9RingBuf *)ctx;

    if (rb == 0 || rb->lostFmt == 0)
        return 0U;
    return (uint32_t)rb->lostFmt(out, (Q9_u32)lost_count);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_RingBufToCommon / Q9M_RingBufFromCommon
// Description:  Syncs the 68k Q9RingBuf descriptor with a temporary Q9K_RingBuf view.
// Parameter:    Q9RingBuf *rb                    68k descriptor
//               Q9K_RingBuf *k                   common descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_RingBufToCommon(Q9RingBuf *rb, Q9K_RingBuf *k)
{
    k->data = rb->data;
    k->size = (uint32_t)rb->size;
    k->write_off = (uint32_t)rb->writeOff;
    k->read_off = (uint32_t)rb->readOff;
    k->used = (uint32_t)rb->used;
    k->written_count = (uint32_t)rb->writtenCount;
    k->lost_count = (uint32_t)rb->lostCount;
    k->lost_fmt = (rb->lostFmt != 0) ? Q9M_RingBufLostBridge : NULL;
    k->lost_ctx = rb;
    k->mode = rb->mode;
    k->id = rb->id;
    k->name[0] = '\0';
}

static void Q9M_RingBufFromCommon(Q9RingBuf *rb, const Q9K_RingBuf *k)
{
    rb->writeOff = (Q9_u32)k->write_off;
    rb->readOff = (Q9_u32)k->read_off;
    rb->used = (Q9_u32)k->used;
    rb->writtenCount = (Q9_u32)k->written_count;
    rb->lostCount = (Q9_u32)k->lost_count;
}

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
    Q9K_RingBuf k;
    Q9_u32 i;

    q9k_ringbuf_init(&k, data, (uint32_t)size, id, name, mode);
    rb->data = k.data;
    rb->size = (Q9_u32)k.size;
    rb->lostFmt = 0;
    rb->mode = k.mode;
    rb->id = k.id;
    Q9M_RingBufFromCommon(rb, &k);
    for (i = 0; i < sizeof(rb->name); ++i)
        rb->name[i] = k.name[i];
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9RingBufSetLostFormatter
// Description:  Sets the marker formatter.
// Parameter:    Q9RingBuf *rb                    description block
//               Q9RingBufLostFmt fmt             formatter, 0 = none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9RingBufSetLostFormatter(Q9RingBuf *rb, Q9RingBufLostFmt fmt)
{
    rb->lostFmt = fmt;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9RingBufWrite
// Description:  Writes one record via kernel_common/q9k_ringbuf_write.
// Parameter:    Q9RingBuf *rb                    description block
//               const Q9_u8 *rec                 record
//               Q9_u32 recLen                    full record length
// Return:       int                              1 = written, 0 = dropped
//-------------------------------------------------------------------------------------------------
int Q9RingBufWrite(Q9RingBuf *rb, const Q9_u8 *rec, Q9_u32 recLen)
{
    Q9K_RingBuf k;
    int ok;

    Q9M_RingBufToCommon(rb, &k);
    ok = q9k_ringbuf_write(&k, rec, (uint32_t)recLen);
    Q9M_RingBufFromCommon(rb, &k);
    return ok ? 1 : 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9RingBufRead
// Description:  Copies whole records via kernel_common/q9k_ringbuf_read.
// Parameter:    Q9RingBuf *rb                    description block
//               Q9_u8 *dst                       target
//               Q9_u32 maxBytes                  target size
//               Q9_u32 *lostOut                  optional: receives the lost counter
// Return:       Q9_u32                           bytes copied
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9RingBufRead(Q9RingBuf *rb, Q9_u8 *dst, Q9_u32 maxBytes, Q9_u32 *lostOut)
{
    Q9K_RingBuf k;
    uint32_t lost = 0U;
    uint32_t copied;

    Q9M_RingBufToCommon(rb, &k);
    copied = q9k_ringbuf_read(&k, dst, (uint32_t)maxBytes, &lost);
    Q9M_RingBufFromCommon(rb, &k);
    if (lostOut != 0)
        *lostOut = (Q9_u32)lost;
    return (Q9_u32)copied;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9RingBufClear
// Description:  Drops the content; the counters stay.
// Parameter:    Q9RingBuf *rb                    description block
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9RingBufClear(Q9RingBuf *rb)
{
    Q9K_RingBuf k;

    Q9M_RingBufToCommon(rb, &k);
    q9k_ringbuf_clear(&k);
    Q9M_RingBufFromCommon(rb, &k);
}
