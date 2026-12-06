/*-------------------------------------------------------------------------------------------------
 * File:         q9k_trace.h
 *
 * Description:  Portable Q9-System service trace wire format (12-byte big-endian record head)
 *               and filter logic, shared by kernel_68k and ready for kernel_x86 / kernel_arm64.
 *               Decoupled from kernel addresses (caller passes tick, fine time, and PID); pairs
 *               directly with q9k_ringbuf via q9k_trace_lost_formatter.
 *               Plain C89/C11, supports external and header-only linkage (see q9k_base.h).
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
 *
 * Record head (12 bytes, followed by n bytes payload), big-endian wire format:
 *   +0  1  record type (Q9K_TRACE_REC_*)
 *   +1  1  record length in bytes (head included, matches Q9K_RINGBUF_LENOFF == 1)
 *   +2  1  callcode or internal function id
 *   +3  1  bits 0-3 depth, bit 4 carry (error return), bit 5 truncated payload
 *   +4  2  process id (big-endian)
 *   +6  4  ticks since boot (big-endian)
 *   +10 2  fine time within the tick (big-endian)
 *   +12 n  payload, by record type (total length <= Q9K_TRACE_MAX_REC)
 */

#ifndef Q9K_TRACE_H
#define Q9K_TRACE_H

#include "q9k_base.h"
#include "q9k_endian.h"

#define Q9K_TRACE_HDR_LEN          12U

/* Record types */
#define Q9K_TRACE_REC_ENTRY         1U
#define Q9K_TRACE_REC_RETURN        2U
#define Q9K_TRACE_REC_INTERN_ENTRY  3U
#define Q9K_TRACE_REC_INTERN_RETURN 4U
#define Q9K_TRACE_REC_LOST          5U
#define Q9K_TRACE_REC_PROCINFO      6U
#define Q9K_TRACE_REC_TIMEBASE      7U

/* Flag byte (+3) */
#define Q9K_TRACE_FLAG_DEPTH_MASK   0x0FU /* bits 0-3 */
#define Q9K_TRACE_FLAG_CARRY        0x10U /* bit 4 */
#define Q9K_TRACE_FLAG_TRUNC        0x20U /* bit 5 */

/* Record and name bounds */
#define Q9K_TRACE_MAX_NAME         15U
#define Q9K_TRACE_MAX_REC          64U

/* Filter kinds */
#define Q9K_TRACE_FILTER_PID        1U
#define Q9K_TRACE_FILTER_USER       2U
#define Q9K_TRACE_FILTER_PATH       3U
#define Q9K_TRACE_FILTER_FILEID     4U
#define Q9K_TRACE_FILTER_ERRORONLY  5U
#define Q9K_TRACE_FILTER_DETAIL     6U

/* Sentinel value for "no path filter / unknown path" */
#define Q9K_TRACE_PATH_ANY         0xFFFFU

/* Syscall / internal function bitmask: 256 bits = 32 bytes (bit N in byte N/8, LSB first). */
#define Q9K_TRACE_MASK_BYTES       32U
#define Q9K_TRACE_MASK_BITS       256U

typedef struct Q9K_TraceFilter {
    uint8_t  syscall_mask[Q9K_TRACE_MASK_BYTES];
    uint8_t  internal_mask[Q9K_TRACE_MASK_BYTES];
    uint16_t pid;        /* 0 = all */
    uint16_t user;       /* group.user packed (high = group, low = user), 0 = all */
    uint16_t path;       /* process path number, Q9K_TRACE_PATH_ANY = no filter */
    uint32_t file_id;    /* file id (device + sector), 0 = no filter */
    uint8_t  error_only; /* 0 / 1 */
    uint8_t  detail;     /* 1..3 (internal records require detail >= 3) */
} Q9K_TraceFilter;

/* Input of the filter decision. */
typedef struct Q9K_TraceEvent {
    uint8_t  rec_type;   /* Q9K_TRACE_REC_* */
    uint8_t  code;       /* callcode (types 1/2) or internal function id (types 3/4) */
    uint16_t pid;
    uint16_t user;
    uint16_t path;       /* Q9K_TRACE_PATH_ANY = no path number known */
    uint32_t file_id;    /* 0 = no file id known */
    int      is_return;
    int      carry_set;
} Q9K_TraceEvent;

/* Decoded 12-byte record head. */
typedef struct Q9K_TraceRecHdr {
    uint8_t  rec_type;
    uint8_t  rec_len;
    uint8_t  code;
    uint8_t  flags;
    uint16_t pid;
    uint32_t tick;
    uint16_t fine_time;
} Q9K_TraceRecHdr;

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_trace_filter_init
 * Description:  Initializes a trace filter to defaults: all syscalls enabled, internal functions
 *               disabled, no pid/user/path/file filter, error_only = 0, detail = 1.
 * Parameter:    Q9K_TraceFilter *f               filter to initialize (no-op if NULL)
 * Return:       void
 *-------------------------------------------------------------------------------------------------*/
Q9K_API void q9k_trace_filter_init(Q9K_TraceFilter *f);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_trace_mask_set / q9k_trace_mask_clear / q9k_trace_mask_test
 * Description:  Set, clear, or test bit `code` (0..255) in a 32-byte trace mask. Out-of-range
 *               codes (>= 256) or NULL mask pointers are safely ignored / return Q9K_FALSE.
 * Parameter:    uint8_t *mask                    32-byte mask array
 *               uint32_t code                    callcode or internal function id (0..255)
 * Return:       void / int (Q9K_TRUE if set, Q9K_FALSE otherwise)
 *-------------------------------------------------------------------------------------------------*/
Q9K_API void q9k_trace_mask_set(uint8_t *mask, uint32_t code);
Q9K_API void q9k_trace_mask_clear(uint8_t *mask, uint32_t code);
Q9K_API int  q9k_trace_mask_test(const uint8_t *mask, uint32_t code);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_trace_should_log
 * Description:  Decides whether an event passes the trace filter. Internal records require
 *               detail >= 3 and their bit in internal_mask; syscall records require their bit in
 *               syscall_mask. When error_only is set, return records without carry_set are
 *               dropped (entry records pass so callers can correlate outcomes).
 * Parameter:    const Q9K_TraceFilter *f         filter
 *               const Q9K_TraceEvent *ev         event
 * Return:       int                              Q9K_TRUE = log, Q9K_FALSE = drop
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_trace_should_log(const Q9K_TraceFilter *f, const Q9K_TraceEvent *ev);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_trace_build_record
 * Description:  Encodes an entry/return or internal entry/return record into `out` (at least
 *               Q9K_TRACE_MAX_REC bytes). Payloads longer than Q9K_TRACE_MAX_REC - Q9K_TRACE_HDR_LEN
 *               are truncated and flagged with Q9K_TRACE_FLAG_TRUNC.
 * Parameter:    uint8_t *out                     output buffer (at least Q9K_TRACE_MAX_REC bytes)
 *               uint8_t rec_type, code           Q9K_TRACE_REC_* (1..4), callcode/function id
 *               uint32_t depth                   nesting depth (masked to 0..15)
 *               int carry_set                    non-zero sets Q9K_TRACE_FLAG_CARRY
 *               uint16_t pid, uint32_t tick, uint16_t fine_time   header fields
 *               const uint8_t *payload, uint32_t payload_len      payload bytes
 * Return:       uint32_t                         encoded length in bytes, or 0 on invalid input
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_trace_build_record(uint8_t *out, uint8_t rec_type, uint8_t code,
                                        uint32_t depth, int carry_set,
                                        uint16_t pid, uint32_t tick, uint16_t fine_time,
                                        const uint8_t *payload, uint32_t payload_len);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_trace_build_lost_record / _procinfo_record / _timebase_record
 * Description:  Encodes fixed-payload control records:
 *                 - type 5 (LOST):     16 bytes (12-byte head + 4-byte BE lost_count)
 *                 - type 6 (PROCINFO): 14 bytes (12-byte head + 2-byte BE user)
 *                 - type 7 (TIMEBASE): 16 bytes (12-byte head + 4-byte BE time_raw, pid = 0)
 * Parameter:    uint8_t *out                     output buffer (returns 0 if NULL)
 *               ...                              header fields and payload value
 * Return:       uint32_t                         encoded length in bytes, or 0 if out is NULL
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_trace_build_lost_record(uint8_t *out, uint16_t pid, uint32_t tick,
                                             uint16_t fine_time, uint32_t lost_count);
Q9K_API uint32_t q9k_trace_build_procinfo_record(uint8_t *out, uint16_t pid, uint32_t tick,
                                                 uint16_t fine_time, uint16_t user);
Q9K_API uint32_t q9k_trace_build_timebase_record(uint8_t *out, uint32_t tick, uint16_t fine_time,
                                                 uint32_t time_raw);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_trace_decode_header
 * Description:  Decodes a 12-byte big-endian record head into *hdr.
 * Parameter:    const uint8_t *rec               record bytes (at least Q9K_TRACE_HDR_LEN bytes)
 *               Q9K_TraceRecHdr *hdr             output struct
 * Return:       int                              Q9K_TRUE on success, Q9K_FALSE if NULL argument
 *-------------------------------------------------------------------------------------------------*/
Q9K_API int q9k_trace_decode_header(const uint8_t *rec, Q9K_TraceRecHdr *hdr);

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_trace_lost_formatter
 * Description:  Lost-record marker formatter matching Q9K_RingBufLostFmt: emits a 16-byte LOST
 *               record with pid/tick/fine_time set to 0.
 * Parameter:    uint8_t *out                     output buffer (at least 16 bytes)
 *               uint32_t lost_count              dropped record count
 *               void *ctx                        unused (required by Q9K_RingBufLostFmt)
 * Return:       uint32_t                         encoded length (16), or 0 if out is NULL
 *-------------------------------------------------------------------------------------------------*/
Q9K_API uint32_t q9k_trace_lost_formatter(uint8_t *out, uint32_t lost_count, void *ctx);

#ifdef Q9K_HEADER_ONLY
#include "q9k_trace.c"
#endif

#endif /* Q9K_TRACE_H */
