//-------------------------------------------------------------------------------------------------
// File:         q9m68k_event.c
//
// Description:  Q$Event (callcode $53): events, a kind of multiple-value semaphore. An event is
//               a 32-byte system variable with a name, a value and two fixed increments: one is
//               added when a waiter takes the event, one when it is signalled. A waiter names a
//               value range in which it wants to be woken. Example: a printer pool with start
//               value = number of printers, wait increment -1, signal increment +1.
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
// Function code in D1.w:
//    0 link        A0 = name                                   -> D0.l = id
//    1 unlink      D0.l = id
//    2 create      D0.l = start value, D2.w = wait increment, D3.w = signal increment,
//                  A0 = name                                   -> D0.l = id
//    3 delete      A0 = name
//    4 wait        D0.l = id, D2.l = min, D3.l = max           -> D1.l = value
//    5 wait rel.   as wait, range relative to the current value -> D1/D2/D3
//    6 read        D0.l = id                                   -> D1.l = value
//    7 info        D0.l = index, A0 = buffer                   -> D0.l = index, buffer filled
//    8 signal      D0.l = id
//    9 pulse       D0.l = id, D2.l = pulse value
//   10 set         D0.l = id, D2.l = new value                 -> D1.l = old value
//   11 set rel.    D0.l = id, D2.l = increment                 -> D1.l = old value
// Bit 15 of the function word (signal, set, set rel., pulse): wake all waiters in range.
//
// Entry (32 bytes): id (word), name (12 bytes), value (long), wait increment (word), signal
// increment (word), use count (word), first and last waiter (longs).
//
// Waiting: a value inside the waiter's range gets the wait increment added and the call returns
// at once. Otherwise the caller goes to a FIFO queue until a signal brings the value into range.
// Signal: the signal increment is added once per call; then the first waiter in range is woken
// and the wait increment added, and so on while more waiters match (one only without bit 15).
// Adding the signal increment again per woken waiter would let the printer pool counter grow on
// every wake-up.
//
// Error numbers: $BD bad event id, $BE event not found, $BF event busy, $EB bad name, $F8 table
// full.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

#define Q9M_E_EVNTID 0xBDU
#define Q9M_E_EVNF   0xBEU
#define Q9M_E_EVBUSY 0xBFU
#define Q9M_E_BNAM   0xEBU
#define Q9M_E_EVFULL 0xF8U   // table full
#ifndef Q9M_E_UNKSVC
#define Q9M_E_UNKSVC 0xD0U
#endif

// Event table: fixed pool of 16 entries, after the exception nesting counter ($1C00).
#ifndef Q9M_EVENT_BASE
#define Q9M_EVENT_BASE  0x1C10UL
#endif
#define Q9M_EVENT_SLOTS 16UL

// Field offsets; a 64-bit test host overrides them (its 8-byte accesses would overlap).
#ifndef Q9M_EVENT_STRIDE
#define Q9M_EVENT_STRIDE    32UL
#define Q9M_EVENT_OFF_ID     0UL   // word
#define Q9M_EVENT_OFF_NAME   2UL   // 12 bytes
#define Q9M_EVENT_OFF_VALUE 14UL   // long
#define Q9M_EVENT_OFF_INCW  18UL   // word
#define Q9M_EVENT_OFF_INCS  20UL   // word
#define Q9M_EVENT_OFF_LINK  22UL   // word
#define Q9M_EVENT_OFF_QNEXT 24UL   // long
#define Q9M_EVENT_OFF_QPREV 28UL   // long
#endif
#define Q9M_EVENT_NAME_MAX 11UL    // at most 11 characters

#define Q9M_EVENT_SLOT(i) (Q9M_EVENT_BASE + (i) * Q9M_EVENT_STRIDE)

// Running counter for event ids, right after the table. The id is not just the table index:
// the high word carries a serial number, so an old id never reaches a slot that was used again.
#ifndef Q9M_EVENT_NEXTID
#define Q9M_EVENT_NEXTID (Q9M_EVENT_BASE + Q9M_EVENT_SLOTS * Q9M_EVENT_STRIDE)
#endif

// The range a process waits for belongs to the process (several waiters may name different
// ranges): two kernel fields of the descriptor.
#ifndef Q9M_PROCDESC_EVMIN_OFF
#define Q9M_PROCDESC_EVMIN_OFF 0x1D0UL
#define Q9M_PROCDESC_EVMAX_OFF 0x1D4UL
#endif
#ifndef Q9M_READYQ_NEXT_OFF
#define Q9M_READYQ_NEXT_OFF 0x30UL
#endif
#ifndef Q9_D_PROC
#define Q9_D_PROC 0x04CUL
#endif

extern int    Q9M_ProcAProc(Q9_u32 desc, Q9_u16 *outError);   // q9m68k_procapi.c
extern Q9_u32 Q9M_SchedFirstPick(void);                       // q9m68k_sched.c
extern void   Q9M_SetFrameReg(Q9_u32 frameBase, Q9_u32 regIndex, Q9_u32 value);
                                                              // q9m68k_firstproc.c

// Saved stack pointer in the descriptor: waking up finds the waiter's registers through it.
#ifndef Q9M_PROCDESC_SAVEDSP_OFF
#define Q9M_PROCDESC_SAVEDSP_OFF 0x08UL
#endif

// D1 in the saved registers (movem.l d0-d7/a0-a6: d0 at index 0, d1 at index 1).
#define Q9M_FRAMEREG_D1 1UL

#ifndef Q9M_CELL_ACCESSORS_PROVIDED
static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
#endif
#ifndef Q9M_EVENT_SMALL_ACCESSORS
static Q9_u16 Q9M_GetU16(Q9_u32 addr) { return *(volatile Q9_u16 *)addr; }
static void   Q9M_SetU16(Q9_u32 addr, Q9_u16 value) { *(volatile Q9_u16 *)addr = value; }
static Q9_u8  Q9M_GetU8(Q9_u32 addr) { return *(volatile Q9_u8 *)addr; }
static void   Q9M_SetU8(Q9_u32 addr, Q9_u8 value) { *(volatile Q9_u8 *)addr = value; }
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventSlotFree
// Description:  A slot is free when its id word is 0 (serial numbers start at 1).
// Parameter:    Q9_u32 slot                      table index
// Return:       int                              1 if free, else 0
//-------------------------------------------------------------------------------------------------
static int Q9M_EventSlotFree(Q9_u32 slot)
{
    return Q9M_GetU16(Q9M_EVENT_SLOT(slot) + Q9M_EVENT_OFF_ID) == 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventNameChar / Q9M_EventNameMatches
// Description:  The name in a call need not be NUL-terminated (the caller's pointer is moved
//               past it), so a name ends at the first character that is no name character.
// Parameter:    Q9_u8 c                          character (NameChar)
//               Q9_u32 slot                      table index (NameMatches)
//               Q9_u32 nameAddr                  name of the caller (NameMatches)
// Return:       int                              1 if a name character / the names match
//-------------------------------------------------------------------------------------------------
static int Q9M_EventNameChar(Q9_u8 c)
{
    return (c > 0x20U && c < 0x7FU) ? 1 : 0;
}

static int Q9M_EventNameMatches(Q9_u32 slot, Q9_u32 nameAddr)
{
    Q9_u32 entry = Q9M_EVENT_SLOT(slot) + Q9M_EVENT_OFF_NAME;
    Q9_u32 i;

    for (i = 0UL; i < Q9M_EVENT_NAME_MAX; i++) {
        Q9_u8 want = Q9M_GetU8(entry + i);
        Q9_u8 have = Q9M_GetU8(nameAddr + i);

        if (want == 0U)
            return Q9M_EventNameChar(have) ? 0 : 1;   // both ended
        if (!Q9M_EventNameChar(have) || have != want)
            return 0;
    }
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventNameLength
// Description:  Length of a name in a call.
// Parameter:    Q9_u32 nameAddr                  name
// Return:       Q9_u32                           length, 0 if empty or too long (bad name)
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_EventNameLength(Q9_u32 nameAddr)
{
    Q9_u32 i;

    if (nameAddr == 0UL)
        return 0UL;
    for (i = 0UL; i <= Q9M_EVENT_NAME_MAX; i++) {
        if (!Q9M_EventNameChar(Q9M_GetU8(nameAddr + i)))
            break;
    }
    return (i == 0UL || i > Q9M_EVENT_NAME_MAX) ? 0UL : i;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventFindByName
// Description:  Table index of the event with this name.
// Parameter:    Q9_u32 nameAddr                  name
// Return:       long                             index, -1 if not found
//-------------------------------------------------------------------------------------------------
long Q9M_EventFindByName(Q9_u32 nameAddr)
{
    Q9_u32 i;

    for (i = 0UL; i < Q9M_EVENT_SLOTS; i++) {
        if (!Q9M_EventSlotFree(i) && Q9M_EventNameMatches(i, nameAddr))
            return (long)i;
    }
    return -1L;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventFindById
// Description:  Table index of an id. The low word is the index, the high word the serial
//               number; both are checked.
// Parameter:    Q9_u32 id                        event id
// Return:       long                             index, -1 if the id is not valid
//-------------------------------------------------------------------------------------------------
long Q9M_EventFindById(Q9_u32 id)
{
    Q9_u32 slot = id & 0xFFFFUL;

    if (slot >= Q9M_EVENT_SLOTS)
        return -1L;
    if (Q9M_EventSlotFree(slot))
        return -1L;
    if (Q9M_GetU16(Q9M_EVENT_SLOT(slot) + Q9M_EVENT_OFF_ID)
        != (Q9_u16)((id >> 16) & 0xFFFFUL))
        return -1L;
    return (long)slot;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventCreate
// Description:  Function create. A second event of the same name is refused (busy). The use
//               count starts at 1: the creator holds the event until it unlinks it.
// Parameter:    Q9_u32 nameAddr                  name
//               Q9_u32 initialValue              start value
//               Q9_u16 waitInc, signalInc        increments
//               Q9_u32 *outId                    receives the id
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_EventCreate(Q9_u32 nameAddr, Q9_u32 initialValue,
                    Q9_u16 waitInc, Q9_u16 signalInc,
                    Q9_u32 *outId, Q9_u16 *outError)
{
    Q9_u32 len = Q9M_EventNameLength(nameAddr);
    Q9_u32 i, slot, entry, serial;

    if (len == 0UL) {
        *outError = Q9M_E_BNAM;
        return 0;
    }
    if (Q9M_EventFindByName(nameAddr) >= 0L) {
        *outError = Q9M_E_EVBUSY;
        return 0;
    }

    slot = Q9M_EVENT_SLOTS;
    for (i = 0UL; i < Q9M_EVENT_SLOTS; i++) {
        if (Q9M_EventSlotFree(i)) { slot = i; break; }
    }
    if (slot == Q9M_EVENT_SLOTS) {
        *outError = Q9M_E_EVFULL;
        return 0;
    }

    serial = Q9M_GetU32(Q9M_EVENT_NEXTID) + 1UL;
    if (serial == 0UL || serial > 0xFFFFUL)
        serial = 1UL;                       // a word, and 0 means "free"
    Q9M_SetU32(Q9M_EVENT_NEXTID, serial);

    entry = Q9M_EVENT_SLOT(slot);
    Q9M_SetU16(entry + Q9M_EVENT_OFF_ID, (Q9_u16)serial);
    for (i = 0UL; i < Q9M_EVENT_NAME_MAX + 1UL; i++) {
        Q9M_SetU8(entry + Q9M_EVENT_OFF_NAME + i,
                  (i < len) ? Q9M_GetU8(nameAddr + i) : 0U);
    }
    Q9M_SetU32(entry + Q9M_EVENT_OFF_VALUE, initialValue);
    Q9M_SetU16(entry + Q9M_EVENT_OFF_INCW, waitInc);
    Q9M_SetU16(entry + Q9M_EVENT_OFF_INCS, signalInc);
    Q9M_SetU16(entry + Q9M_EVENT_OFF_LINK, 1U);
    Q9M_SetU32(entry + Q9M_EVENT_OFF_QNEXT, 0UL);
    Q9M_SetU32(entry + Q9M_EVENT_OFF_QPREV, 0UL);

    *outId = (serial << 16) | slot;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventDelete
// Description:  Function delete, by name; only with a use count of 0.
// Parameter:    Q9_u32 nameAddr                  name
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_EventDelete(Q9_u32 nameAddr, Q9_u16 *outError)
{
    long slot;

    if (Q9M_EventNameLength(nameAddr) == 0UL) {
        *outError = Q9M_E_BNAM;
        return 0;
    }
    slot = Q9M_EventFindByName(nameAddr);
    if (slot < 0L) {
        *outError = Q9M_E_EVNF;
        return 0;
    }
    if (Q9M_GetU16(Q9M_EVENT_SLOT((Q9_u32)slot) + Q9M_EVENT_OFF_LINK) != 0U) {
        *outError = Q9M_E_EVBUSY;
        return 0;
    }
    Q9M_SetU16(Q9M_EVENT_SLOT((Q9_u32)slot) + Q9M_EVENT_OFF_ID, 0U);   // id 0: slot is free
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventLink
// Description:  Function link: id of the named event, use count + 1.
// Parameter:    Q9_u32 nameAddr                  name
//               Q9_u32 *outId                    receives the id
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_EventLink(Q9_u32 nameAddr, Q9_u32 *outId, Q9_u16 *outError)
{
    long slot;
    Q9_u32 entry;

    if (Q9M_EventNameLength(nameAddr) == 0UL) {
        *outError = Q9M_E_BNAM;
        return 0;
    }
    slot = Q9M_EventFindByName(nameAddr);
    if (slot < 0L) {
        *outError = Q9M_E_EVNF;
        return 0;
    }
    entry = Q9M_EVENT_SLOT((Q9_u32)slot);
    Q9M_SetU16(entry + Q9M_EVENT_OFF_LINK,
               (Q9_u16)(Q9M_GetU16(entry + Q9M_EVENT_OFF_LINK) + 1U));
    *outId = ((Q9_u32)Q9M_GetU16(entry + Q9M_EVENT_OFF_ID) << 16) | (Q9_u32)slot;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventUnlink
// Description:  Function unlink: use count - 1 (not below 0). At 0 the event is not deleted;
//               that is left to the caller.
// Parameter:    Q9_u32 id                        event id
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_EventUnlink(Q9_u32 id, Q9_u16 *outError)
{
    long slot = Q9M_EventFindById(id);
    Q9_u32 entry;
    Q9_u16 count;

    if (slot < 0L) {
        *outError = Q9M_E_EVNTID;
        return 0;
    }
    entry = Q9M_EVENT_SLOT((Q9_u32)slot);
    count = Q9M_GetU16(entry + Q9M_EVENT_OFF_LINK);
    if (count != 0U)
        Q9M_SetU16(entry + Q9M_EVENT_OFF_LINK, (Q9_u16)(count - 1U));
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventRead
// Description:  Function read: the value, unchanged.
// Parameter:    Q9_u32 id                        event id
//               Q9_u32 *outValue                 receives the value
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_EventRead(Q9_u32 id, Q9_u32 *outValue, Q9_u16 *outError)
{
    long slot = Q9M_EventFindById(id);

    if (slot < 0L) {
        *outError = Q9M_E_EVNTID;
        return 0;
    }
    *outValue = Q9M_GetU32(Q9M_EVENT_SLOT((Q9_u32)slot) + Q9M_EVENT_OFF_VALUE);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventAddSaturating
// Description:  Adds with saturation at $80000000 / $7FFFFFFF (no wrap-around). The sign is
//               taken from bit 31 explicitly: the value is 32 bits wide, a compiler's long need
//               not be (on a 64-bit host $80000010 would be positive otherwise).
// Parameter:    Q9_u32 value                     32-bit signed value
//               long delta                       increment
// Return:       Q9_u32                           result
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_EventAddSaturating(Q9_u32 value, long delta)
{
    long v = (long)(value & 0x7FFFFFFFUL);
    long r;

    if (value & 0x80000000UL)
        v -= 0x40000000L + 0x40000000L;   // two steps, so a 32-bit target does not overflow

    r = v + delta;
    if (r > 0x7FFFFFFFL || (delta > 0L && r < v))
        return 0x7FFFFFFFUL;
    if (r < -0x40000000L - 0x40000000L || (delta < 0L && r > v))
        return 0x80000000UL;
    return (Q9_u32)r & 0xFFFFFFFFUL;
}

// Wait queue: head and tail in the event, the processes chained through the field the active
// queue uses (a process is in one queue only; while it waits it cannot run, see q9m68k_sema.c).

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventValueInRange
// Description:  Signed 32-bit range test (sign from bit 31, see Q9M_EventAddSaturating).
// Parameter:    Q9_u32 value, minValue, maxValue  value and range
// Return:       int                              1 if min <= value <= max
//-------------------------------------------------------------------------------------------------
static int Q9M_EventValueInRange(Q9_u32 value, Q9_u32 minValue, Q9_u32 maxValue)
{
    long v   = (long)(value    & 0x7FFFFFFFUL);
    long lo  = (long)(minValue & 0x7FFFFFFFUL);
    long hi  = (long)(maxValue & 0x7FFFFFFFUL);

    if (value    & 0x80000000UL) v  -= 0x40000000L + 0x40000000L;
    if (minValue & 0x80000000UL) lo -= 0x40000000L + 0x40000000L;
    if (maxValue & 0x80000000UL) hi -= 0x40000000L + 0x40000000L;
    return (v >= lo && v <= hi) ? 1 : 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventEnqueue
// Description:  Appends a process to the wait queue of an event.
// Parameter:    Q9_u32 entry                     event entry
//               Q9_u32 desc                      process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_EventEnqueue(Q9_u32 entry, Q9_u32 desc)
{
    Q9_u32 tail = Q9M_GetU32(entry + Q9M_EVENT_OFF_QPREV);

    Q9M_SetU32(desc + Q9M_READYQ_NEXT_OFF, 0UL);
    if (tail == 0UL)
        Q9M_SetU32(entry + Q9M_EVENT_OFF_QNEXT, desc);
    else
        Q9M_SetU32(tail + Q9M_READYQ_NEXT_OFF, desc);
    Q9M_SetU32(entry + Q9M_EVENT_OFF_QPREV, desc);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventDequeueInRange
// Description:  Takes the first waiter whose range contains the value out of the queue. The
//               whole queue is searched: a waiter with a range that does not match must not
//               block the ones behind it.
// Parameter:    Q9_u32 entry                     event entry
//               Q9_u32 value                     event value
// Return:       Q9_u32                           process descriptor, 0 if nobody matches
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_EventDequeueInRange(Q9_u32 entry, Q9_u32 value)
{
    Q9_u32 node = Q9M_GetU32(entry + Q9M_EVENT_OFF_QNEXT);
    Q9_u32 prev = 0UL;

    while (node != 0UL) {
        Q9_u32 next = Q9M_GetU32(node + Q9M_READYQ_NEXT_OFF);

        if (Q9M_EventValueInRange(value,
                                  Q9M_GetU32(node + Q9M_PROCDESC_EVMIN_OFF),
                                  Q9M_GetU32(node + Q9M_PROCDESC_EVMAX_OFF))) {
            if (prev == 0UL)
                Q9M_SetU32(entry + Q9M_EVENT_OFF_QNEXT, next);
            else
                Q9M_SetU32(prev + Q9M_READYQ_NEXT_OFF, next);
            if (next == 0UL)
                Q9M_SetU32(entry + Q9M_EVENT_OFF_QPREV, prev);
            Q9M_SetU32(node + Q9M_READYQ_NEXT_OFF, 0UL);
            return node;
        }
        prev = node;
        node = next;
    }
    return 0UL;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventSignalCommon
// Description:  Common part of signal, set, set rel. and pulse: sets the new value and works the
//               queue: a matching waiter gets the value (before its wait increment) written into
//               D1 of its saved registers before it can run (it returns through movem/rte), then
//               the value moves on by the wait increment. Pulse restores the old value instead
//               and wakes nobody.
// Parameter:    Q9_u32 id                        event id
//               Q9_u32 newValue                  new value
//               int restore                      nonzero: restore the old value (pulse)
//               int wakeAll                      nonzero: wake all waiters in range
//               Q9_u32 *outPrevious              optional: receives the old value
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
static int Q9M_EventSignalCommon(Q9_u32 id, Q9_u32 newValue, int restore,
                                 int wakeAll,
                                 Q9_u32 *outPrevious, Q9_u16 *outError)
{
    long slot = Q9M_EventFindById(id);
    Q9_u32 entry, previous;

    if (slot < 0L) {
        *outError = Q9M_E_EVNTID;
        return 0;
    }
    entry = Q9M_EVENT_SLOT((Q9_u32)slot);
    previous = Q9M_GetU32(entry + Q9M_EVENT_OFF_VALUE);
    Q9M_SetU32(entry + Q9M_EVENT_OFF_VALUE, newValue);

    if (!restore) {
        Q9_u32 entryValue = newValue;
        Q9_u16 waitInc = Q9M_GetU16(entry + Q9M_EVENT_OFF_INCW);
        int rounds = 0;

        for (;;) {
            Q9_u32 waiter = Q9M_EventDequeueInRange(entry, entryValue);
            Q9_u16 werr = 0U;

            if (waiter == 0UL)
                break;
            Q9M_SetFrameReg(Q9M_GetU32(waiter + Q9M_PROCDESC_SAVEDSP_OFF),
                            Q9M_FRAMEREG_D1, entryValue);
            (void)Q9M_ProcAProc(waiter, &werr);
            entryValue = Q9M_EventAddSaturating(entryValue, (long)(short)waitInc);
            Q9M_SetU32(entry + Q9M_EVENT_OFF_VALUE, entryValue);
            rounds++;
            if (!wakeAll)
                break;
            // Guard against a broken queue: there cannot be more rounds than process slots.
            if (rounds > (int)Q9M_EVENT_SLOTS * 4)
                break;
        }
    }

    if (restore)
        Q9M_SetU32(entry + Q9M_EVENT_OFF_VALUE, previous);

    if (outPrevious != 0)
        *outPrevious = previous;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventSignal / Q9M_EventSet / Q9M_EventSetRelative / Q9M_EventPulse
// Description:  Functions signal (value + signal increment), set (new value), set rel.
//               (value + delta) and pulse (value for the moment of the call only).
// Parameter:    Q9_u32 id                        event id
//               Q9_u32 newValue / long delta / Q9_u32 pulseValue   new value or increment
//               int wakeAll                      nonzero: wake all waiters in range
//               Q9_u32 *outPrevious              receives the old value (set, set rel.)
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_EventSignal(Q9_u32 id, int wakeAll, Q9_u16 *outError)
{
    long slot = Q9M_EventFindById(id);
    Q9_u32 entry, value;

    if (slot < 0L) {
        *outError = Q9M_E_EVNTID;
        return 0;
    }
    entry = Q9M_EVENT_SLOT((Q9_u32)slot);
    value = Q9M_EventAddSaturating(
                Q9M_GetU32(entry + Q9M_EVENT_OFF_VALUE),
                (long)(short)Q9M_GetU16(entry + Q9M_EVENT_OFF_INCS));
    return Q9M_EventSignalCommon(id, value, 0, wakeAll, 0, outError);
}

int Q9M_EventSet(Q9_u32 id, Q9_u32 newValue, int wakeAll,
                 Q9_u32 *outPrevious, Q9_u16 *outError)
{
    return Q9M_EventSignalCommon(id, newValue, 0, wakeAll, outPrevious, outError);
}

int Q9M_EventSetRelative(Q9_u32 id, long delta, int wakeAll,
                         Q9_u32 *outPrevious, Q9_u16 *outError)
{
    long slot = Q9M_EventFindById(id);
    Q9_u32 value;

    if (slot < 0L) {
        *outError = Q9M_E_EVNTID;
        return 0;
    }
    value = Q9M_EventAddSaturating(
                Q9M_GetU32(Q9M_EVENT_SLOT((Q9_u32)slot) + Q9M_EVENT_OFF_VALUE),
                delta);
    return Q9M_EventSignalCommon(id, value, 0, wakeAll, outPrevious, outError);
}

int Q9M_EventPulse(Q9_u32 id, Q9_u32 pulseValue, int wakeAll, Q9_u16 *outError)
{
    return Q9M_EventSignalCommon(id, pulseValue, 1, wakeAll, 0, outError);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventInfo
// Description:  Function info: copies the 32-byte entry of the first active event with an index
//               >= startIndex (only the low word of D0 counts).
// Parameter:    Q9_u32 startIndex                first index
//               Q9_u32 bufAddr                   buffer (32 bytes)
//               Q9_u32 *outIndex                 receives the index found
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 if no event is at or above
//-------------------------------------------------------------------------------------------------
int Q9M_EventInfo(Q9_u32 startIndex, Q9_u32 bufAddr,
                  Q9_u32 *outIndex, Q9_u16 *outError)
{
    Q9_u32 i;

    if (bufAddr == 0UL) {
        *outError = Q9M_E_EVNTID;
        return 0;
    }
    for (i = startIndex & 0xFFFFUL; i < Q9M_EVENT_SLOTS; i++) {
        if (!Q9M_EventSlotFree(i)) {
            Q9_u32 entry = Q9M_EVENT_SLOT(i);
            Q9_u32 k;
            for (k = 0UL; k < Q9M_EVENT_STRIDE; k++)
                Q9M_SetU8(bufAddr + k, Q9M_GetU8(entry + k));
            *outIndex = i;
            return 1;
        }
    }
    *outError = Q9M_E_EVNTID;   // index above all active events
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventWaitCheck
// Description:  First part of wait: is the value in range? If yes, the wait increment is added
//               at once. If not, the assembler side saves the registers first and then calls
//               Q9M_EventWaitEnqueue (queued earlier, the waiter would carry a stale stack
//               pointer; same split as for Q$Sema).
// Parameter:    Q9_u32 id                        event id
//               Q9_u32 minValue, maxValue        range
//               Q9_u32 *outValue                 receives the value before the increment
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 = continue at once; 0 with *outError == 0 =
//                                                must wait; 0 with an error = failure
//-------------------------------------------------------------------------------------------------
int Q9M_EventWaitCheck(Q9_u32 id, Q9_u32 minValue, Q9_u32 maxValue,
                       Q9_u32 *outValue, Q9_u16 *outError)
{
    long slot = Q9M_EventFindById(id);
    Q9_u32 entry, value;

    *outError = 0U;
    if (slot < 0L) {
        *outError = Q9M_E_EVNTID;
        return 0;
    }
    entry = Q9M_EVENT_SLOT((Q9_u32)slot);
    value = Q9M_GetU32(entry + Q9M_EVENT_OFF_VALUE);
    *outValue = value;

    if (!Q9M_EventValueInRange(value, minValue, maxValue))
        return 0;                       // wait, no error

    Q9M_SetU32(entry + Q9M_EVENT_OFF_VALUE,
               Q9M_EventAddSaturating(value,
                   (long)(short)Q9M_GetU16(entry + Q9M_EVENT_OFF_INCW)));
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_EventWaitEnqueue
// Description:  Second part of wait, after the registers are saved: stores the range in the
//               caller's descriptor, queues it and picks the next process.
// Parameter:    Q9_u32 id                        event id
//               Q9_u32 minValue, maxValue        range
//               Q9_u32 *outNext                  receives the next process (0 = none)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_EventWaitEnqueue(Q9_u32 id, Q9_u32 minValue, Q9_u32 maxValue,
                          Q9_u32 *outNext)
{
    long slot = Q9M_EventFindById(id);
    Q9_u32 self = Q9M_GetU32(Q9_D_PROC);

    *outNext = 0UL;
    if (slot < 0L || self == 0UL)
        return;

    Q9M_SetU32(self + Q9M_PROCDESC_EVMIN_OFF, minValue);
    Q9M_SetU32(self + Q9M_PROCDESC_EVMAX_OFF, maxValue);
    Q9M_EventEnqueue(Q9M_EVENT_SLOT((Q9_u32)slot), self);
    *outNext = Q9M_SchedFirstPick();
}

// Bridge: the registers differ per function, so the assembler side passes D0/D2/D3 and A0 in
// and takes back what the function returns.
#ifndef Q9M_EVENT_SCRATCH_FUNC
#define Q9M_EVENT_SCRATCH_FUNC  0x1E20UL // Q9_u32: D1.w in = function
#define Q9M_EVENT_SCRATCH_D0    0x1E24UL // Q9_u32: D0.l in / out
#define Q9M_EVENT_SCRATCH_D1    0x1E28UL // Q9_u32: D1.l out
#define Q9M_EVENT_SCRATCH_D2    0x1E2CUL // Q9_u32: D2.l in
#define Q9M_EVENT_SCRATCH_D3    0x1E30UL // Q9_u32: D3.l in
#define Q9M_EVENT_SCRATCH_A0    0x1E34UL // Q9_u32: A0 in
#define Q9M_EVENT_SCRATCH_ERROR 0x1E38UL // Q9_u32: D1.w out on error
#define Q9M_EVENT_SCRATCH_OK    0x1E3CUL // Q9_u32: 0/1
#define Q9M_EVENT_SCRATCH_WAIT  0x1E44UL // Q9_u32: 1 = caller must wait
#define Q9M_EVENT_SCRATCH_NEXT  0x1E48UL // Q9_u32: next process
#endif

#define Q9M_EV_LINK  0U
#define Q9M_EV_UNLNK 1U
#define Q9M_EV_CREAT 2U
#define Q9M_EV_DELET 3U
#define Q9M_EV_WAIT  4U
#define Q9M_EV_WAITR 5U
#define Q9M_EV_READ  6U
#define Q9M_EV_INFO  7U
#define Q9M_EV_SIGNL 8U
#define Q9M_EV_PULSE 9U
#define Q9M_EV_SET  10U
#define Q9M_EV_SETR 11U

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysEventImpl
// Description:  Bridge for Q$Event: selects the function (bit 15 of the function word is the
//               "wake all" switch). For wait rel. the range is made absolute and returned in
//               D2/D3. A waiter that must block sets the wait cell; the assembler side then
//               saves the registers and calls Q9M_SysEventWaitImpl.
// Parameter:    none (scratch cells)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysEventImpl(void)
{
    Q9_u32 rawFunc = Q9M_GetU32(Q9M_EVENT_SCRATCH_FUNC);
    Q9_u32 func = rawFunc & 0x7FFFUL;
    int wakeAll = (rawFunc & 0x8000UL) ? 1 : 0;
    Q9_u32 d0   = Q9M_GetU32(Q9M_EVENT_SCRATCH_D0);
    Q9_u32 d2   = Q9M_GetU32(Q9M_EVENT_SCRATCH_D2);
    Q9_u32 a0   = Q9M_GetU32(Q9M_EVENT_SCRATCH_A0);
    Q9_u32 out  = 0UL;
    Q9_u16 err  = 0U;
    int ok = 0;

    Q9M_SetU32(Q9M_EVENT_SCRATCH_OK, 0UL);
    Q9M_SetU32(Q9M_EVENT_SCRATCH_WAIT, 0UL);

    switch (func) {
    case Q9M_EV_CREAT:
        ok = Q9M_EventCreate(a0, d0,
                             (Q9_u16)Q9M_GetU32(Q9M_EVENT_SCRATCH_D2),
                             (Q9_u16)Q9M_GetU32(Q9M_EVENT_SCRATCH_D3),
                             &out, &err);
        if (ok) Q9M_SetU32(Q9M_EVENT_SCRATCH_D0, out);
        break;
    case Q9M_EV_DELET:
        ok = Q9M_EventDelete(a0, &err);
        break;
    case Q9M_EV_LINK:
        ok = Q9M_EventLink(a0, &out, &err);
        if (ok) Q9M_SetU32(Q9M_EVENT_SCRATCH_D0, out);
        break;
    case Q9M_EV_UNLNK:
        ok = Q9M_EventUnlink(d0, &err);
        break;
    case Q9M_EV_READ:
        ok = Q9M_EventRead(d0, &out, &err);
        if (ok) Q9M_SetU32(Q9M_EVENT_SCRATCH_D1, out);
        break;
    case Q9M_EV_SIGNL:
        ok = Q9M_EventSignal(d0, wakeAll, &err);
        break;
    case Q9M_EV_PULSE:
        ok = Q9M_EventPulse(d0, d2, wakeAll, &err);
        break;
    case Q9M_EV_SET:
        ok = Q9M_EventSet(d0, d2, wakeAll, &out, &err);
        if (ok) Q9M_SetU32(Q9M_EVENT_SCRATCH_D1, out);
        break;
    case Q9M_EV_SETR:
        ok = Q9M_EventSetRelative(d0, (long)(signed long)d2, wakeAll, &out, &err);
        if (ok) Q9M_SetU32(Q9M_EVENT_SCRATCH_D1, out);
        break;
    case Q9M_EV_INFO:
        ok = Q9M_EventInfo(d0, a0, &out, &err);
        if (ok) Q9M_SetU32(Q9M_EVENT_SCRATCH_D0, out);
        break;
    case Q9M_EV_WAIT:
    case Q9M_EV_WAITR:
        {
            Q9_u32 lo = d2;
            Q9_u32 hi = Q9M_GetU32(Q9M_EVENT_SCRATCH_D3);

            if (func == Q9M_EV_WAITR) {
                // relative to the current value; returned as absolute limits
                Q9_u32 now = 0UL;
                Q9_u16 rerr = 0U;
                if (!Q9M_EventRead(d0, &now, &rerr)) {
                    err = rerr; ok = 0; break;
                }
                lo = Q9M_EventAddSaturating(now, (long)(signed long)d2);
                hi = Q9M_EventAddSaturating(now, (long)(signed long)hi);
                Q9M_SetU32(Q9M_EVENT_SCRATCH_D2, lo);
                Q9M_SetU32(Q9M_EVENT_SCRATCH_D3, hi);
            }

            ok = Q9M_EventWaitCheck(d0, lo, hi, &out, &err);
            Q9M_SetU32(Q9M_EVENT_SCRATCH_D1, out);
            if (!ok && err == 0U) {
                Q9M_SetU32(Q9M_EVENT_SCRATCH_WAIT, 1UL);
                Q9M_SetU32(Q9M_EVENT_SCRATCH_D2, lo);
                Q9M_SetU32(Q9M_EVENT_SCRATCH_D3, hi);
                Q9M_SetU32(Q9M_EVENT_SCRATCH_OK, 1UL);
                return;
            }
        }
        break;
    default:
        err = Q9M_E_UNKSVC;
        ok = 0;
        break;
    }

    if (!ok) {
        Q9M_SetU32(Q9M_EVENT_SCRATCH_ERROR, (Q9_u32)err);
        return;
    }
    Q9M_SetU32(Q9M_EVENT_SCRATCH_OK, 1UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysEventWaitImpl
// Description:  Second part of wait, called by the assembler side after saving the registers.
// Parameter:    none (scratch cells)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysEventWaitImpl(void)
{
    Q9_u32 next = 0UL;

    Q9M_EventWaitEnqueue(Q9M_GetU32(Q9M_EVENT_SCRATCH_D0),
                         Q9M_GetU32(Q9M_EVENT_SCRATCH_D2),
                         Q9M_GetU32(Q9M_EVENT_SCRATCH_D3),
                         &next);
    Q9M_SetU32(Q9M_EVENT_SCRATCH_NEXT, next);
}
