//-------------------------------------------------------------------------------------------------
// File:         q9m68k_dbg.c
//
// Description:  Q$Q9Dbg (callcode $7F) and the service trace: trace ring buffer instance,
//               filters, entry/return hooks of the system call dispatcher, configuration. Only
//               built into the development kernel (Q9M_DEBUG); in the other kernel this file
//               is empty.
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
// Memory: the 64 KB buffer is requested at boot with Q9M_ProcSRqMem (no static C array). The
// bookkeeping (read/write offsets, counters, filters, trap nesting) lives in named cells from
// $2000 on, below the end of the kernel globals at $8000; the two 32-byte filter masks are
// cells as well. ringbuf and trace are plain logic blocks without Q9M_DEBUG and are always
// compiled (unused in the other kernel).

#include "q9m68k_config.h"
#include "q9m68k_ringbuf.h"
#include "q9m68k_trace.h"
#include "q9m68k_dbg.h"

#ifdef Q9M_DEBUG

extern int Q9M_ProcSRqMem(Q9_u32 requestedSize, Q9_u32 *outAddr,
                           Q9_u32 *outSize, Q9_u16 *outError);

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_PutU32(Q9_u32 addr, Q9_u32 v) { *(volatile Q9_u32 *)addr = v; }
static Q9_u8  Q9M_GetU8(Q9_u32 addr) { return *(volatile Q9_u8 *)addr; }
static void   Q9M_PutU8(Q9_u32 addr, Q9_u8 v) { *(volatile Q9_u8 *)addr = v; }

// Cells; each can be pointed to a test buffer by defining it before the #include.
#ifndef Q9DBG_A_BUF_ADDR
#define Q9DBG_A_BUF_ADDR     0x2000UL // Q9_u32: buffer from Q9M_ProcSRqMem (0 = none)
#endif
#ifndef Q9DBG_A_BUF_SIZE
#define Q9DBG_A_BUF_SIZE     0x2004UL // Q9_u32: size granted
#endif
#ifndef Q9DBG_A_WRITE_OFF
#define Q9DBG_A_WRITE_OFF    0x2008UL // Q9_u32
#endif
#ifndef Q9DBG_A_READ_OFF
#define Q9DBG_A_READ_OFF     0x200CUL // Q9_u32
#endif
#ifndef Q9DBG_A_USED
#define Q9DBG_A_USED         0x2010UL // Q9_u32
#endif
#ifndef Q9DBG_A_WRITTEN
#define Q9DBG_A_WRITTEN      0x2014UL // Q9_u32
#endif
#ifndef Q9DBG_A_LOST
#define Q9DBG_A_LOST         0x2018UL // Q9_u32
#endif
#ifndef Q9DBG_A_MODE
#define Q9DBG_A_MODE         0x201CUL // Q9_u32: low byte used
#endif
#ifndef Q9DBG_A_ENABLED
#define Q9DBG_A_ENABLED      0x2020UL // Q9_u32: 0/1, trace on/off
#endif
#ifndef Q9DBG_A_OUTMODE
#define Q9DBG_A_OUTMODE      0x2024UL // Q9_u32: Q9DBG_OUT_*
#endif
#ifndef Q9DBG_A_SYSCALL_MASK
#define Q9DBG_A_SYSCALL_MASK 0x2028UL // 32 bytes, up to $2047
#endif
#ifndef Q9DBG_A_INTERN_MASK
#define Q9DBG_A_INTERN_MASK  0x2048UL // 32 bytes, up to $2067
#endif
#ifndef Q9DBG_A_FILT_PID
#define Q9DBG_A_FILT_PID     0x2068UL // Q9_u32
#endif
#ifndef Q9DBG_A_FILT_USER
#define Q9DBG_A_FILT_USER    0x206CUL // Q9_u32
#endif
#ifndef Q9DBG_A_FILT_PATH
#define Q9DBG_A_FILT_PATH    0x2070UL // Q9_u32
#endif
#ifndef Q9DBG_A_FILT_FILEID
#define Q9DBG_A_FILT_FILEID  0x2074UL // Q9_u32
#endif
#ifndef Q9DBG_A_FILT_ERRONLY
#define Q9DBG_A_FILT_ERRONLY 0x2078UL // Q9_u32
#endif
#ifndef Q9DBG_A_FILT_DETAIL
#define Q9DBG_A_FILT_DETAIL  0x207CUL // Q9_u32
#endif
#ifndef Q9DBG_A_TRAP_DEPTH
#define Q9DBG_A_TRAP_DEPTH   0x2080UL // Q9_u32: nesting depth of Q9M_TrapDispatch
#endif
#ifndef Q9DBG_A_TRAP_CODE
#define Q9DBG_A_TRAP_CODE    0x2084UL // Q9DBG_TRAP_MAXDEPTH x Q9_u32, up to $20A3
#endif
#ifndef Q9DBG_A_TRAP_PID
#define Q9DBG_A_TRAP_PID     0x20A4UL // Q9DBG_TRAP_MAXDEPTH x Q9_u32, up to $20C3
#endif
#ifndef Q9DBG_A_TRAP_TICK
#define Q9DBG_A_TRAP_TICK    0x20C4UL // Q9DBG_TRAP_MAXDEPTH x Q9_u32, up to $20E3
#endif
// next free address $20E4

#define Q9DBG_TRAP_MAXDEPTH 8
#define Q9DBG_BUF_REQUEST   65536UL

// Dispatcher cell (Q9M_TrapDispatch, q9m68k_entry.a): current callcode as a word, low byte
// at +1 (big endian). Only read here.
#ifndef Q9DBG_A_DISPATCH_CODE_LOW
#define Q9DBG_A_DISPATCH_CODE_LOW 0x1371UL   // Q9_u8: low byte of Q9M_DispatchCallCode ($1370)
#endif

// Cells written by the assembler stubs: one for the return hook, one group for Q$Q9Dbg.
#ifndef Q9DBG_A_RET_CARRY
#define Q9DBG_A_RET_CARRY    0x20E4UL // Q9_u32: set by the return stub, 0/1
#endif

#ifndef Q9DBG_A_SVC_FN
#define Q9DBG_A_SVC_FN       0x20E8UL // Q9_u32: D0.w of the Q$Q9Dbg caller
#endif
#ifndef Q9DBG_A_SVC_D1
#define Q9DBG_A_SVC_D1       0x20ECUL
#endif
#ifndef Q9DBG_A_SVC_D2
#define Q9DBG_A_SVC_D2       0x20F0UL
#endif
#ifndef Q9DBG_A_SVC_D3
#define Q9DBG_A_SVC_D3       0x20F4UL
#endif
#ifndef Q9DBG_A_SVC_A0
#define Q9DBG_A_SVC_A0       0x20F8UL // pointer value as Q9_u32
#endif
#ifndef Q9DBG_A_SVC_OUT_D0
#define Q9DBG_A_SVC_OUT_D0   0x20FCUL
#endif
#ifndef Q9DBG_A_SVC_OUT_D1
#define Q9DBG_A_SVC_OUT_D1   0x2100UL
#endif
#ifndef Q9DBG_A_SVC_OUT_D2
#define Q9DBG_A_SVC_OUT_D2   0x2104UL
#endif
#ifndef Q9DBG_A_SVC_OUT_ERR
#define Q9DBG_A_SVC_OUT_ERR  0x2108UL // 0 = success, else error
#endif
// next free address $210C

// Stack address of the caller's registers d0, d1, d2, a0, a1 saved by the hooks (4 bytes
// each, in this order). 0 = no register source (host tests, early boot).
#ifndef Q9DBG_A_REGS
#define Q9DBG_A_REGS         0x2118UL
#endif

//-------------------------------------------------------------------------------------------------
// Function:     LostFormatterBridge / LoadRingBuf / StoreRingBuf / LoadFilter / StoreFilter
// Description:  Build the ring buffer and filter structures from the cells and write them back.
// Parameter:    Q9RingBuf *rb / Q9TraceFilter *f   structure to fill or store
// Return:       void (LostFormatterBridge: length of the "records lost" record)
//-------------------------------------------------------------------------------------------------
static Q9_u32 LostFormatterBridge(Q9_u8 *out, Q9_u32 lostCount)
{
    return Q9TraceLostRecordFormatter(out, lostCount);
}

static void LoadRingBuf(Q9RingBuf *rb)
{
    rb->data = (Q9_u8 *)(unsigned long)Q9M_GetU32(Q9DBG_A_BUF_ADDR);
    rb->size = Q9M_GetU32(Q9DBG_A_BUF_SIZE);
    rb->writeOff = Q9M_GetU32(Q9DBG_A_WRITE_OFF);
    rb->readOff = Q9M_GetU32(Q9DBG_A_READ_OFF);
    rb->used = Q9M_GetU32(Q9DBG_A_USED);
    rb->writtenCount = Q9M_GetU32(Q9DBG_A_WRITTEN);
    rb->lostCount = Q9M_GetU32(Q9DBG_A_LOST);
    rb->mode = (Q9_u8)Q9M_GetU32(Q9DBG_A_MODE);
    rb->id = Q9DBG_RING_TRACE;
    rb->name[0] = 't'; rb->name[1] = 'r'; rb->name[2] = 'a';
    rb->name[3] = 'c'; rb->name[4] = 'e'; rb->name[5] = '\0';
    rb->lostFmt = LostFormatterBridge;
}

static void StoreRingBuf(const Q9RingBuf *rb)
{
    Q9M_PutU32(Q9DBG_A_WRITE_OFF, rb->writeOff);
    Q9M_PutU32(Q9DBG_A_READ_OFF, rb->readOff);
    Q9M_PutU32(Q9DBG_A_USED, rb->used);
    Q9M_PutU32(Q9DBG_A_WRITTEN, rb->writtenCount);
    Q9M_PutU32(Q9DBG_A_LOST, rb->lostCount);
}

static void LoadFilter(Q9TraceFilter *f)
{
    int i;
    for (i = 0; i < Q9TRACE_MASK_BYTES; i++)
        f->syscallMask[i] = Q9M_GetU8(Q9DBG_A_SYSCALL_MASK + (Q9_u32)i);
    for (i = 0; i < Q9TRACE_MASK_BYTES; i++)
        f->internalMask[i] = Q9M_GetU8(Q9DBG_A_INTERN_MASK + (Q9_u32)i);
    f->pid = (Q9_u16)Q9M_GetU32(Q9DBG_A_FILT_PID);
    f->user = (Q9_u16)Q9M_GetU32(Q9DBG_A_FILT_USER);
    f->path = (Q9_u16)Q9M_GetU32(Q9DBG_A_FILT_PATH);
    f->fileId = Q9M_GetU32(Q9DBG_A_FILT_FILEID);
    f->errorOnly = (Q9_u8)Q9M_GetU32(Q9DBG_A_FILT_ERRONLY);
    f->detail = (Q9_u8)Q9M_GetU32(Q9DBG_A_FILT_DETAIL);
}

static void StoreFilter(const Q9TraceFilter *f)
{
    int i;
    for (i = 0; i < Q9TRACE_MASK_BYTES; i++)
        Q9M_PutU8(Q9DBG_A_SYSCALL_MASK + (Q9_u32)i, f->syscallMask[i]);
    for (i = 0; i < Q9TRACE_MASK_BYTES; i++)
        Q9M_PutU8(Q9DBG_A_INTERN_MASK + (Q9_u32)i, f->internalMask[i]);
    Q9M_PutU32(Q9DBG_A_FILT_PID, f->pid);
    Q9M_PutU32(Q9DBG_A_FILT_USER, f->user);
    Q9M_PutU32(Q9DBG_A_FILT_PATH, f->path);
    Q9M_PutU32(Q9DBG_A_FILT_FILEID, f->fileId);
    Q9M_PutU32(Q9DBG_A_FILT_ERRONLY, f->errorOnly);
    Q9M_PutU32(Q9DBG_A_FILT_DETAIL, f->detail);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_DbgInit
// Description:  Called by q9m68k_cinit.c after Q9M_ArenaInit. A failed allocation does not stop
//               the boot: the trace just stays without effect (buffer size 0, visible through
//               function 0). Trace starts switched off.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_DbgInit(void)
{
    Q9_u32 addr = 0, size = 0;
    Q9_u16 err = 0;
    Q9TraceFilter f;

    if (Q9M_ProcSRqMem(Q9DBG_BUF_REQUEST, &addr, &size, &err)) {
        Q9M_PutU32(Q9DBG_A_BUF_ADDR, addr);
        Q9M_PutU32(Q9DBG_A_BUF_SIZE, size);
    } else {
        Q9M_PutU32(Q9DBG_A_BUF_ADDR, 0);
        Q9M_PutU32(Q9DBG_A_BUF_SIZE, 0);
    }

    Q9M_PutU32(Q9DBG_A_WRITE_OFF, 0);
    Q9M_PutU32(Q9DBG_A_READ_OFF, 0);
    Q9M_PutU32(Q9DBG_A_USED, 0);
    Q9M_PutU32(Q9DBG_A_WRITTEN, 0);
    Q9M_PutU32(Q9DBG_A_LOST, 0);
    Q9M_PutU32(Q9DBG_A_MODE, Q9RB_MODE_OVERWRITE);
    Q9M_PutU32(Q9DBG_A_ENABLED, 0);
    Q9M_PutU32(Q9DBG_A_OUTMODE, Q9DBG_OUT_RINGBUF);

    Q9TraceFilterInit(&f);
    StoreFilter(&f);

    Q9M_PutU32(Q9DBG_A_TRAP_DEPTH, 0);
}

// Work area of the hooks. The hooks run on the stack of the calling process, often deeply
// nested (fork -> load -> manager -> file manager); 200 bytes of local structures overflowed a
// small process stack there. On the target the area is therefore fixed at $2200 (512 bytes,
// after the bookkeeping cells), on the host a static variable. The hooks lock interrupts
// meanwhile (q9m68k_entry.a), so no second process uses it.
//
// Payload from detail level 2: d0, d1, d2, a0, a1 of the caller (5 x 4 bytes, big endian;
// inputs at entry, outputs at return), for calls with a name parameter (A0) followed by one
// length byte and up to Q9TRACE_MAX_NAME characters. In a record, payload length = record
// length - 12; more than Q9DBG_PAY_REGS bytes means a name follows.
#ifndef Q9DBG_A_CUR_PROC
#define Q9DBG_A_CUR_PROC     0x004CUL // current process descriptor
#endif
#define Q9DBG_PD_ID          0x00UL   // process id (word)
#define Q9DBG_PD_USER        0x14UL   // group (word) . user (word)

#define Q9DBG_PAY_REGS 20
#define Q9DBG_PAY_MAX  (Q9DBG_PAY_REGS + 1 + Q9TRACE_MAX_NAME)

typedef struct Q9DbgScratch {
    Q9RingBuf     rb;
    Q9TraceFilter f;
    Q9TraceEvent  ev;
    Q9_u8         rec[Q9TRACE_MAX_REC];
    Q9_u8         pay[Q9DBG_PAY_MAX];
} Q9DbgScratch;
typedef char Q9DbgScratchFits[(sizeof(Q9DbgScratch) <= 0x200) ? 1 : -1];
#if defined(_OSK)
#define Q9DBG_SCRATCH ((Q9DbgScratch *)0x2200UL)
#else
static Q9DbgScratch g_q9dbgScratch;
#define Q9DBG_SCRATCH (&g_q9dbgScratch)
#endif

// Saved A0 from the register block (a host test overrides it: its pointers do not fit into
// 4 bytes).
#ifndef Q9DBG_NAME_ADDR_LIMIT
#define Q9DBG_NAME_ADDR_LIMIT 0xff000000UL   // I/O above: never read as a name
#endif
#ifndef Q9DBG_SAVED_A0
//-------------------------------------------------------------------------------------------------
// Function:     GetBE32
// Description:  Reads a big-endian long byte by byte, so the address may be odd.
// Parameter:    Q9_u32 addr                      address
// Return:       Q9_u32                           value
//-------------------------------------------------------------------------------------------------
static Q9_u32 GetBE32(Q9_u32 addr)
{
    return ((Q9_u32)Q9M_GetU8(addr) << 24) | ((Q9_u32)Q9M_GetU8(addr + 1) << 16) |
           ((Q9_u32)Q9M_GetU8(addr + 2) << 8) | (Q9_u32)Q9M_GetU8(addr + 3);
}
#define Q9DBG_SAVED_A0(regs) GetBE32((regs) + 12)
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_DbgTakesName
// Description:  Tells whether A0 of a call points to a name or path.
// Parameter:    Q9_u8 code                       callcode
// Return:       int                              1 if yes
//-------------------------------------------------------------------------------------------------
static int Q9M_DbgTakesName(Q9_u8 code)
{
    switch (code) {
    case 0x00: case 0x01: case 0x03: case 0x05:   // Q$Link Q$Load Q$Fork Q$Chain
    case 0x10: case 0x21:                         // Q$PrsNam Q$TLink
    case 0x80: case 0x83: case 0x84: case 0x85:   // Q$Attach Q$Create Q$Open Q$MakDir
    case 0x86: case 0x87:                         // Q$ChgDir Q$Delete
        return 1;
    default:
        return 0;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_DbgSavedD0 / Q9M_DbgPath
// Description:  Process path number of an I/O call for the path filter: in D0.w; for open and
//               create only after a successful return.
// Parameter:    Q9_u8 recType                    record type (entry or return)
//               Q9_u8 code                       callcode
//               int carrySet                     carry at return
//               Q9_u32 regs                      saved register block
// Return:       Q9_u16                           path number, $FFFF if there is none
//-------------------------------------------------------------------------------------------------
static Q9_u16 Q9M_DbgSavedD0(Q9_u32 regs)
{
    return (Q9_u16)(((Q9_u16)Q9M_GetU8(regs + 2) << 8) | Q9M_GetU8(regs + 3));
}

static Q9_u16 Q9M_DbgPath(Q9_u8 recType, Q9_u8 code, int carrySet, Q9_u32 regs)
{
    if (regs == 0)
        return 0xffff;
    if (recType == Q9TRACE_REC_ENTRY) {
        if (code == 0x82 || (code >= 0x88 && code <= 0x8f))
            return Q9M_DbgSavedD0(regs);
        return 0xffff;
    }
    if (recType == Q9TRACE_REC_RETURN) {
        if (code == 0x83 || code == 0x84) {
            if (carrySet)
                return 0xffff;
            return Q9M_DbgSavedD0(regs);
        }
        if (code == 0x82 || (code >= 0x88 && code <= 0x8f))
            return Q9M_DbgSavedD0(regs);
    }
    return 0xffff;
}

//-------------------------------------------------------------------------------------------------
// Function:     BuildPayload
// Description:  Builds the payload of a record in w->pay (see above).
// Parameter:    Q9DbgScratch *w                  work area
//               Q9_u8 recType                    record type
//               Q9_u8 code                       callcode
// Return:       Q9_u32                           payload length, 0 = none
//-------------------------------------------------------------------------------------------------
static Q9_u32 BuildPayload(Q9DbgScratch *w, Q9_u8 recType, Q9_u8 code)
{
    Q9_u32 regs = Q9M_GetU32(Q9DBG_A_REGS);
    Q9_u32 i, n;
    Q9_u32 namePtr;

    if (w->f.detail < 2 || regs == 0)
        return 0;
    if (recType != Q9TRACE_REC_ENTRY && recType != Q9TRACE_REC_RETURN)
        return 0;
    for (i = 0; i < Q9DBG_PAY_REGS; i++)
        w->pay[i] = Q9M_GetU8(regs + i);
    n = Q9DBG_PAY_REGS;
    if (recType == Q9TRACE_REC_ENTRY && Q9M_DbgTakesName(code)) {
        namePtr = Q9DBG_SAVED_A0(regs);
        if (namePtr != 0 && namePtr < Q9DBG_NAME_ADDR_LIMIT) {
            Q9_u32 len = 0;
            while (len < Q9TRACE_MAX_NAME) {
                Q9_u8 c = Q9M_GetU8(namePtr + len);
                if (c <= 0x20 || c >= 0x7f)   // end of the name (also blank, CR, NUL)
                    break;
                w->pay[n + 1 + len] = c;
                len++;
            }
            w->pay[n] = (Q9_u8)len;
            n += 1 + len;
        }
    }
    return n;
}

//-------------------------------------------------------------------------------------------------
// Function:     LogCommon
// Description:  Builds an event, applies the filter and writes the record to the ring buffer.
//               Group and user go into the filter as one byte each; larger ids stay unknown
//               instead of matching wrongly.
// Parameter:    Q9_u8 recType                    record type
//               Q9_u8 code                       callcode or function id
//               unsigned depth                   nesting depth
//               int carrySet                     carry at return
//               Q9_u16 pid                       process id
//               Q9_u32 tick                      tick count
// Return:       void
//-------------------------------------------------------------------------------------------------
static void LogCommon(Q9_u8 recType, Q9_u8 code, unsigned depth,
                       int carrySet, Q9_u16 pid, Q9_u32 tick)
{
    Q9DbgScratch *w = Q9DBG_SCRATCH;
    Q9_u32 recLen, regs;

    if (Q9M_GetU32(Q9DBG_A_ENABLED) == 0)
        return;
    if (Q9M_GetU32(Q9DBG_A_BUF_ADDR) == 0)
        return;                          // boot allocation failed: no trace

    LoadFilter(&w->f);
    w->ev.recType = recType;
    w->ev.code = code;
    w->ev.pid = pid;
    {
        Q9_u32 cur = Q9M_GetU32(Q9DBG_A_CUR_PROC);
        Q9_u32 groupUser = cur != 0 ? Q9M_GetU32(cur + Q9DBG_PD_USER) : 0;
        Q9_u32 group = groupUser >> 16;
        Q9_u32 user = groupUser & 0xffffUL;
        w->ev.user = (group <= 255UL && user <= 255UL)
                   ? (Q9_u16)((group << 8) | user) : 0;
    }
    regs = Q9M_GetU32(Q9DBG_A_REGS);
    w->ev.path = Q9M_DbgPath(recType, code, carrySet, regs);
    w->ev.fileId = 0;
    w->ev.isReturn = (recType == Q9TRACE_REC_RETURN || recType == Q9TRACE_REC_INTERN_RETURN);
    w->ev.carrySet = carrySet;

    if (!Q9TraceShouldLog(&w->f, &w->ev))
        return;

    recLen = Q9TraceBuildRecord(w->rec, recType, code, depth, carrySet,
                                 pid, tick, 0, w->pay, BuildPayload(w, recType, code));

    LoadRingBuf(&w->rb);
    Q9RingBufWrite(&w->rb, w->rec, recLen);
    StoreRingBuf(&w->rb);
}

#ifndef Q9DBG_A_TICKS
#define Q9DBG_A_TICKS        0x1BE0UL // Q9M_TickCount: timer interrupts since boot
#endif
#define Q9DBG_SLOT(d) ((d) * (Q9_u32)sizeof(Q9_u32))

#define Q9DBG_CALLCODE_SELF  0x7FU    // Q$Q9Dbg itself is never logged

// Depth and callcode stack per process in the descriptor (byte $3E0 = depth, $3E1..$3E8 =
// callcode per level; cleared for new slots by Q9M_ProcPoolAlloc). A global counter went wrong
// whenever a process switched in the middle of a call: sleep, wait, exit, chain, RTE and NProc
// never pass the return hook, every other call returns in the process it started in. Without a
// known process (current process 0: early boot, host tests) the global counter is used.
#define Q9DBG_PD_DEPTH       0x3E0UL  // byte (not $3F8: that is Q9M_PROCDESC_RESUMETRAP_OFF)
#define Q9DBG_PD_CODES       0x3E1UL  // Q9DBG_TRAP_MAXDEPTH bytes

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_DbgNoReturn / Q9M_DbgPid
// Description:  Calls that never pass the return hook (wait, chain, exit, sleep, RTE, NProc);
//               process id of a descriptor.
// Parameter:    Q9_u8 code / Q9_u32 cur          callcode / descriptor
// Return:       int / Q9_u16
//-------------------------------------------------------------------------------------------------
static int Q9M_DbgNoReturn(Q9_u8 code)
{
    return code == 0x04 || code == 0x05 || code == 0x06 || code == 0x0A ||
           code == 0x1E || code == 0x2D;
}

static Q9_u16 Q9M_DbgPid(Q9_u32 cur)
{
    return (Q9_u16)((Q9M_GetU8(cur + Q9DBG_PD_ID) << 8) | Q9M_GetU8(cur + Q9DBG_PD_ID + 1));
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_DbgLogEntryImpl
// Description:  Entry hook, called by Q9M_TrapDispatch right after the callcode is known (before
//               the handler search); the callcode is read from the dispatcher cell $1370.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_DbgLogEntryImpl(void)
{
    Q9_u8 code = Q9M_GetU8(Q9DBG_A_DISPATCH_CODE_LOW);
    Q9_u32 cur = Q9M_GetU32(Q9DBG_A_CUR_PROC);
    Q9_u32 depth;

    if (cur != 0) {
        Q9_u16 pid = Q9M_DbgPid(cur);
        depth = Q9M_GetU8(cur + Q9DBG_PD_DEPTH);
        if (depth >= Q9DBG_TRAP_MAXDEPTH)
            depth = Q9DBG_TRAP_MAXDEPTH - 1;   // never fall silent on stale values
        if (code != Q9DBG_CALLCODE_SELF)
            LogCommon(Q9TRACE_REC_ENTRY, code, (unsigned)depth, 0, pid, Q9M_GetU32(Q9DBG_A_TICKS));
        if (!Q9M_DbgNoReturn(code) && depth + 1 < Q9DBG_TRAP_MAXDEPTH) {
            Q9M_PutU8(cur + Q9DBG_PD_CODES + depth, code);
            Q9M_PutU8(cur + Q9DBG_PD_DEPTH, (Q9_u8)(depth + 1));
        }
        return;
    }

    depth = Q9M_GetU32(Q9DBG_A_TRAP_DEPTH);
    if (depth < Q9DBG_TRAP_MAXDEPTH) {
        Q9M_PutU32(Q9DBG_A_TRAP_CODE + Q9DBG_SLOT(depth), code);
        Q9M_PutU32(Q9DBG_A_TRAP_PID + Q9DBG_SLOT(depth), 0);
        Q9M_PutU32(Q9DBG_A_TRAP_TICK + Q9DBG_SLOT(depth), 0);
        if (code != Q9DBG_CALLCODE_SELF)
            LogCommon(Q9TRACE_REC_ENTRY, code, (unsigned)depth, 0, 0, Q9M_GetU32(Q9DBG_A_TICKS));
    }
    Q9M_PutU32(Q9DBG_A_TRAP_DEPTH, depth + 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_DbgLogReturnImpl
// Description:  Return hook (carry from the return stub). An unbalanced return is ignored.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_DbgLogReturnImpl(void)
{
    int carrySet = (int)Q9M_GetU32(Q9DBG_A_RET_CARRY);
    Q9_u32 cur = Q9M_GetU32(Q9DBG_A_CUR_PROC);
    Q9_u32 depth;

    if (cur != 0) {
        Q9_u8 code;
        depth = Q9M_GetU8(cur + Q9DBG_PD_DEPTH);
        if (depth == 0 || depth > Q9DBG_TRAP_MAXDEPTH)
            return;
        depth--;
        Q9M_PutU8(cur + Q9DBG_PD_DEPTH, (Q9_u8)depth);
        code = Q9M_GetU8(cur + Q9DBG_PD_CODES + depth);
        if (code != Q9DBG_CALLCODE_SELF)
            LogCommon(Q9TRACE_REC_RETURN, code, (unsigned)depth, carrySet, Q9M_DbgPid(cur),
                      Q9M_GetU32(Q9DBG_A_TICKS));
        return;
    }

    depth = Q9M_GetU32(Q9DBG_A_TRAP_DEPTH);
    if (depth == 0)
        return;
    depth--;
    Q9M_PutU32(Q9DBG_A_TRAP_DEPTH, depth);
    if (depth < Q9DBG_TRAP_MAXDEPTH) {
        Q9_u8 code = (Q9_u8)Q9M_GetU32(Q9DBG_A_TRAP_CODE + Q9DBG_SLOT(depth));
        if (code != Q9DBG_CALLCODE_SELF)
            LogCommon(Q9TRACE_REC_RETURN, code, (unsigned)depth, carrySet, 0, Q9M_GetU32(Q9DBG_A_TICKS));
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysFQ9DbgImpl
// Description:  Q$Q9Dbg ($7F), called after the stub has put D0..D3/A0 into the Q9DBG_A_SVC_*
//               cells. Functions (D0.w): version, trace on/off, set/get syscall mask, set
//               filter, set level and output mode, read/clear ring buffer, set internal
//               function mask (Q9DBG_FN_* in q9m68k_dbg.h).
// Parameter:    none
// Return:       int                              1 on success, 0 on failure (the stub sets
//                                                carry and D1 from it)
//-------------------------------------------------------------------------------------------------
int Q9M_SysFQ9DbgImpl(void)
{
    Q9_u32 fn = Q9M_GetU32(Q9DBG_A_SVC_FN);
    Q9_u32 d1 = Q9M_GetU32(Q9DBG_A_SVC_D1);
    Q9_u32 d2 = Q9M_GetU32(Q9DBG_A_SVC_D2);
    Q9_u32 d3 = Q9M_GetU32(Q9DBG_A_SVC_D3);
    Q9_u32 a0 = Q9M_GetU32(Q9DBG_A_SVC_A0);
    Q9RingBuf rb;
    Q9TraceFilter f;

    Q9M_PutU32(Q9DBG_A_SVC_OUT_D0, 0);
    Q9M_PutU32(Q9DBG_A_SVC_OUT_D1, 0);
    Q9M_PutU32(Q9DBG_A_SVC_OUT_D2, 0);

    switch (fn) {
    case Q9DBG_FN_VERSION:
        LoadRingBuf(&rb);
        Q9M_PutU32(Q9DBG_A_SVC_OUT_D0, 1);       // version 1
        Q9M_PutU32(Q9DBG_A_SVC_OUT_D1, rb.size); // buffer size (0 = allocation failed)
        Q9M_PutU32(Q9DBG_A_SVC_OUT_D2, rb.writtenCount);
        return 1;

    case Q9DBG_FN_TRACE_ONOFF:
        Q9M_PutU32(Q9DBG_A_ENABLED, (d1 != 0) ? 1 : 0);
        return 1;

    case Q9DBG_FN_MASK_SET:
        {
            int i;
            for (i = 0; i < Q9TRACE_MASK_BYTES; i++)
                Q9M_PutU8(Q9DBG_A_SYSCALL_MASK + (Q9_u32)i,
                          *(volatile Q9_u8 *)(a0 + (Q9_u32)i));
        }
        return 1;

    case Q9DBG_FN_MASK_GET:
        {
            int i;
            for (i = 0; i < Q9TRACE_MASK_BYTES; i++)
                *(volatile Q9_u8 *)(a0 + (Q9_u32)i) =
                    Q9M_GetU8(Q9DBG_A_SYSCALL_MASK + (Q9_u32)i);
        }
        return 1;

    case Q9DBG_FN_FILTER_SET:
        LoadFilter(&f);
        switch (d1) {
        case Q9DBG_FILTER_PID:       f.pid = (Q9_u16)d2; break;
        case Q9DBG_FILTER_USER:      f.user = (Q9_u16)d2; break;
        case Q9DBG_FILTER_PATH:      f.path = (Q9_u16)d2; break;
        case Q9DBG_FILTER_FILEID:    f.fileId = d2; break;
        case Q9DBG_FILTER_ERRORONLY: f.errorOnly = (Q9_u8)(d2 != 0); break;
        case Q9DBG_FILTER_DETAIL:    f.detail = (Q9_u8)d2; break;
        default:
            Q9M_PutU32(Q9DBG_A_SVC_OUT_ERR, 1);
            return 0;
        }
        StoreFilter(&f);
        return 1;

    case Q9DBG_FN_LEVEL_SET:
        LoadFilter(&f);
        f.detail = (Q9_u8)d1;
        StoreFilter(&f);
        Q9M_PutU32(Q9DBG_A_OUTMODE, d2);
        return 1;

    case Q9DBG_FN_RING_READ:
        if (d3 != Q9DBG_RING_TRACE) {
            Q9M_PutU32(Q9DBG_A_SVC_OUT_ERR, 1);
            return 0;
        }
        {
            Q9_u32 lost = 0;
            Q9_u32 n;
            LoadRingBuf(&rb);
            n = Q9RingBufRead(&rb, (Q9_u8 *)(unsigned long)a0, d2, &lost);
            StoreRingBuf(&rb);
            Q9M_PutU32(Q9DBG_A_SVC_OUT_D0, n);
            Q9M_PutU32(Q9DBG_A_SVC_OUT_D1, rb.readOff);
            Q9M_PutU32(Q9DBG_A_SVC_OUT_D2, lost);
        }
        return 1;

    case Q9DBG_FN_RING_CLEAR:
        if (d3 != Q9DBG_RING_TRACE) {
            Q9M_PutU32(Q9DBG_A_SVC_OUT_ERR, 1);
            return 0;
        }
        LoadRingBuf(&rb);
        Q9RingBufClear(&rb);
        StoreRingBuf(&rb);
        return 1;

    case Q9DBG_FN_IFUNC_MASK:
        {
            int i;
            for (i = 0; i < Q9TRACE_MASK_BYTES; i++)
                Q9M_PutU8(Q9DBG_A_INTERN_MASK + (Q9_u32)i,
                          *(volatile Q9_u8 *)(a0 + (Q9_u32)i));
        }
        return 1;

    default:
        Q9M_PutU32(Q9DBG_A_SVC_OUT_ERR, 1);
        return 0;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_DbgTraceFnEntry / Q9M_DbgTraceFnReturn
// Description:  Tracing of internal kernel functions (macro Q9M_TRACE_FN). The mechanism works
//               and is checked by a host test; instrumenting a function is one line. Only the
//               function id and the depth are recorded so far.
// Parameter:    Q9_u8 funcId                     function id
//               Q9_u32 v1, v2                    values (not recorded yet)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_DbgTraceFnEntry(Q9_u8 funcId, Q9_u32 v1, Q9_u32 v2)
{
    Q9_u32 depth = Q9M_GetU32(Q9DBG_A_TRAP_DEPTH);
    Q9_u8 payload[8];
    (void)v1; (void)v2;
    LogCommon(Q9TRACE_REC_INTERN_ENTRY, funcId,
              (unsigned)(depth > 0 ? depth - 1 : 0), 0, 0, 0);
    (void)payload;
}

void Q9M_DbgTraceFnReturn(Q9_u8 funcId)
{
    Q9_u32 depth = Q9M_GetU32(Q9DBG_A_TRAP_DEPTH);
    LogCommon(Q9TRACE_REC_INTERN_RETURN, funcId,
              (unsigned)(depth > 0 ? depth - 1 : 0), 0, 0, 0);
}

#endif // Q9M_DEBUG
