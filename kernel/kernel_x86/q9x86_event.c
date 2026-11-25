//-------------------------------------------------------------------------------------------------
// File:         q9x86_event.c
//
// Description:  Q9 events (Q$Event). Named events with a 32-bit value, wait and signal increments;
//               processes wait for a value range or for bit patterns and are woken when an
//               operation changes the value. Table, records and the operation rules follow the Q9
//               interface.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Named constants instead of numbers                                       | cla
// 26-11-25| 0.12| Comments: error names instead of numbers, named offsets, wording         | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_event.h"
#include "q9x86_errno.h"
#include "q9x86_osproc.h"
#include "q9x86_string.h"
#include "q9x86_svcnum.h"
#include "q9x86_sysglob.h"

#define EVENT_SLOTS   64U       /* event table size without an init module */
#define EVENT_SLOTS_MIN 8U      /* smallest table taken from an init module */
#define NAME_MAX      63U       /* longest event name */
#define PERM_MASK     0x333U    /* at least one of these permission bits */
#define FREE_SLOT     1U        /* odd table entry: slot unused */
#define FLAG_SEMA     0x0001U   /* record flag: usemaphore */
#define FLAG_RESET    0x0002U   /* record flag: usemaphore needs a reset */
#define ID_INDEX_MASK 0xFFFFU   /* event ID: low half = table index */
#define ID_SEQ_SHIFT  16U       /* event ID: high half = sequence number */
#define ID_SEQ_MASK   0xFFFFU
#define LINK_MAX      0xFFFFU   /* link count saturates here */

/*
 * Notes on the rules of the Q9 interface:
 *   - WAIT/WAITR: the value must lie in [min, max]; on success the wait
 *     increment is added (saturating). WAITR takes min/max relative to
 *     the current value and returns the absolute bounds.
 *   - SIGNL adds the signal increment, SET/PULSE store a value (PULSE
 *     restores the old one afterwards), SETR adds; all of them report
 *     the old value and wake the first satisfied waiter, or every one
 *     with the "activate all" flag.
 *   - Bit waits (ANYSET .. CHANGE) test value & mask; TSTSET also sets
 *     the mask bits once the masked bits are clear.
 *   - A wait ended by a signal fails with Q9_ERR_USIGP and reports the signal.
 *   - TRYWAIT is a range wait that never blocks: EAGAIN (Q9_ERR_EAGAIN).
 *   - Usemaphores (operation flag Q$Usema 0x800): binary semaphores
 *     built on events, wait increment -1, signal increment 1, value 1 =
 *     free. P (WAIT), try P (TRYWAIT) and RESET need min = max = 1.
 *     An operation with the flag on an ordinary event, or without it on
 *     a usemaphore, fails with QErr$EvntID. When the owner ends, the
 *     usemaphore is released and needs a reset: waiters fail with
 *     Q9_ERR_USRST, P and try P too until EV_RESET (Q9_ERR_USNORST when no reset
 *     is needed). Links of a process to usemaphores end with it;
 *     ordinary events stay linked (part of the interface).
 */

static uint8_t *event_table;    /* also in the globals at Q9X_OG_EVENT_TABLE */

/* ---- small helpers --------------------------------------------------------- */

//-------------------------------------------------------------------------------------------------
// Function:     sat_add
// Description:  32-bit signed addition clamped to the int32 range.
// Parameter:    int32_t a                        first value
//               int32_t b                        second value
// Return:       int32_t                          clamped sum
//-------------------------------------------------------------------------------------------------
static int32_t sat_add(int32_t a, int32_t b)
{
    int64_t sum = (int64_t)a + (int64_t)b;

    if (sum > INT32_MAX)
        return INT32_MAX;
    if (sum < INT32_MIN)
        return INT32_MIN;
    return (int32_t)sum;
}

//-------------------------------------------------------------------------------------------------
// Function:     ev_value
// Description:  Current value of an event.
// Parameter:    const uint8_t *ev                event record
// Return:       int32_t                          event value
//-------------------------------------------------------------------------------------------------
static int32_t ev_value(const uint8_t *ev)
{
    return (int32_t)Q9X_PbGet32(ev, Q9X_EVR_VALUE);
}

//-------------------------------------------------------------------------------------------------
// Function:     ev_set_value
// Description:  Set the value of an event.
// Parameter:    uint8_t *ev                      event record
//               int32_t value                    value
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void ev_set_value(uint8_t *ev, int32_t value)
{
    Q9X_PbPut32(ev, Q9X_EVR_VALUE, (uint32_t)value);
}

//-------------------------------------------------------------------------------------------------
// Function:     slot_entry
// Description:  Entry of slot index in the event table (odd = free).
// Parameter:    uint32_t index                   slot number, from 1
// Return:       uint8_t *                        event record or free marker
//-------------------------------------------------------------------------------------------------
static uint8_t *slot_entry(uint32_t index)
{
    return (uint8_t *)Q9X_PbGet32(event_table, 4U * index);
}

//-------------------------------------------------------------------------------------------------
// Function:     slot_set
// Description:  Set the entry of slot index in the event table.
// Parameter:    uint32_t index                   slot number, from 1
//               uint32_t value                   value
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void slot_set(uint32_t index, uint32_t value)
{
    Q9X_PbPut32(event_table, 4U * index, value);
}

//-------------------------------------------------------------------------------------------------
// Function:     fold
// Description:  Upper-case ASCII letter for name comparisons.
// Parameter:    char c                           character
// Return:       char                             upper-case character
//-------------------------------------------------------------------------------------------------
static char fold(char c)
{
    return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

//-------------------------------------------------------------------------------------------------
// Function:     name_length
// Description:  Length of a valid event name, 0 when invalid.
// Parameter:    const char *name                 name
// Return:       uint32_t                         name length, 0 when invalid
//-------------------------------------------------------------------------------------------------
static uint32_t name_length(const char *name)
{
    uint32_t length = 0U;

    if (name == NULL)
        return 0U;
    while (name[length] != '\0' && length <= NAME_MAX)
        ++length;
    return length <= NAME_MAX ? length : 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     find_by_name
// Description:  Find a used event by name (case-insensitive); NULL when unknown.
// Parameter:    const char *name                 name
// Return:       uint8_t *                        event record or NULL
//-------------------------------------------------------------------------------------------------
static uint8_t *find_by_name(const char *name)
{
    uint32_t count = Q9X_PbGet32(event_table, 0U);
    uint32_t i;

    for (i = 1U; i <= count; ++i) {
        uint8_t *ev = slot_entry(i);
        const char *other;
        uint32_t k = 0U;

        if (((uint32_t)ev & 1U) != 0U)
            continue;
        other = (const char *)Q9X_PbGet32(ev, Q9X_EVR_NAME);
        while (fold(other[k]) == fold(name[k]) && name[k] != '\0')
            ++k;
        if (other[k] == '\0' && name[k] == '\0')
            return ev;
    }
    return NULL;
}

//-------------------------------------------------------------------------------------------------
// Function:     find_by_id
// Description:  Event ID -> record; NULL for an invalid or stale ID.
// Parameter:    uint32_t id                      event ID
// Return:       uint8_t *                        event record or NULL
//-------------------------------------------------------------------------------------------------
static uint8_t *find_by_id(uint32_t id)
{
    uint32_t index = id & ID_INDEX_MASK;
    uint8_t *ev;

    if (index == 0U || index > Q9X_PbGet32(event_table, 0U))
        return NULL;
    ev = slot_entry(index);
    if (((uint32_t)ev & 1U) != 0U || Q9X_PbGet32(ev, Q9X_EVR_ID) != id)
        return NULL;
    return ev;
}

/* ---- wait queue ------------------------------------------------------------ */

//-------------------------------------------------------------------------------------------------
// Function:     queue_first
// Description:  First process waiting for an event.
// Parameter:    const uint8_t *ev                event record
// Return:       Q9X_Process *                    process or NULL
//-------------------------------------------------------------------------------------------------
static Q9X_Process *queue_first(const uint8_t *ev)
{
    return (Q9X_Process *)Q9X_PbGet32(ev, Q9X_EVR_QFIRST);
}

//-------------------------------------------------------------------------------------------------
// Function:     queue_append
// Description:  Append a process to the queue of an event.
// Parameter:    uint8_t *ev                      event record
//               Q9X_Process *p                   process
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void queue_append(uint8_t *ev, Q9X_Process *p)
{
    Q9X_Process *last = (Q9X_Process *)Q9X_PbGet32(ev, Q9X_EVR_QLAST);

    p->wait_next = NULL;
    if (last == NULL)
        Q9X_PbPut32(ev, Q9X_EVR_QFIRST, (uint32_t)p);
    else
        last->wait_next = p;
    Q9X_PbPut32(ev, Q9X_EVR_QLAST, (uint32_t)p);
}

//-------------------------------------------------------------------------------------------------
// Function:     queue_remove
// Description:  Remove a process from the queue of an event (no-op when absent).
// Parameter:    uint8_t *ev                      event record
//               Q9X_Process *p                   process
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void queue_remove(uint8_t *ev, Q9X_Process *p)
{
    Q9X_Process *prev = NULL;
    Q9X_Process *cur = queue_first(ev);

    while (cur != NULL && cur != p) {
        prev = cur;
        cur = cur->wait_next;
    }
    if (cur == NULL)
        return;
    if (prev == NULL)
        Q9X_PbPut32(ev, Q9X_EVR_QFIRST, (uint32_t)p->wait_next);
    else
        prev->wait_next = p->wait_next;
    if ((Q9X_Process *)Q9X_PbGet32(ev, Q9X_EVR_QLAST) == p)
        Q9X_PbPut32(ev, Q9X_EVR_QLAST, (uint32_t)prev);
    p->wait_next = NULL;
}

//-------------------------------------------------------------------------------------------------
// Function:     release_waiter
// Description:  Release a waiter: off the queue, out of its sleep.
// Parameter:    uint8_t *ev                      event record
//               Q9X_Process *p                   process
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void release_waiter(uint8_t *ev, Q9X_Process *p)
{
    queue_remove(ev, p);
    p->ev_record = NULL;
    p->ev_block = NULL;
    if (p->state == Q9X_PROC_SLEEPING)
        (void)Q9X_SchedWake(&Q9X_g.sched, p);
}

//-------------------------------------------------------------------------------------------------
// Function:     wait_here
// Description:  Queue the caller on an event and let it sleep until an operation or a signal ends
//               the wait. The waker writes the results into the block. The system process cannot
//               leave the CPU; it waits right here with interrupts enabled until a waker (an
//               interrupt routine) releases it. This happens in the coldstart, when the I/O
//               manager opens the system disk and its driver waits for the disk interrupt.
// Parameter:    uint8_t *ev                      event record
//               uint8_t *block                   caller's parameter block
// Return:       uint32_t                         Q9_ERR_OK (for a sleeping caller the result
//                                                arrives later), or Q9_ERR_USIGP (signal 0) when a
//                                                wake-up mark was pending.
//-------------------------------------------------------------------------------------------------
static uint32_t wait_here(uint8_t *ev, uint8_t *block)
{
    Q9X_Process *cur = Q9X_g.sched.current;

    Q9X_PbPut32(block, Q9X_PB_ERROR, 0U);
    Q9X_PbPut32(block, Q9X_EV_SIGNAL, 0U);
    if (cur->wake_pending != 0U && cur != Q9X_g.sched.idle) {
        /* A wake-up signal that arrived while the
         * process was not blocked ends the wait before it starts. */
        cur->wake_pending = 0U;
        return Q9_ERR_USIGP;
    }
    cur->ev_record = ev;
    cur->ev_block = block;
    queue_append(ev, cur);
    if (cur == Q9X_g.sched.idle) {
        while (cur->ev_record != NULL)
            __asm__ volatile("sti; hlt; cli" : : : "memory");
        return Q9_ERR_OK;
    }
    Q9X_SchedSleep(&Q9X_g.sched, cur, 0U);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     condition_met
// Description:  Whether a waiting block's condition holds for the value; TSTSET also sets its bits
//               (reported through *tstset).
// Parameter:    uint8_t *ev                      event record
//               const uint8_t *block             parameter block of the call
//               int *tstset                      set to 1 when TSTSET changed the value
// Return:       int                              non-zero when the condition holds
//-------------------------------------------------------------------------------------------------
static int condition_met(uint8_t *ev, const uint8_t *block, int *tstset)
{
    uint32_t op = Q9X_PbGet16(block, Q9X_EV_OP) & ~(uint32_t)Q9X_EVOP_SEMA;
    int32_t value = ev_value(ev);
    uint32_t mask = Q9X_PbGet32(block, Q9X_EV_MASK);
    uint32_t bits = (uint32_t)value & mask;

    switch (op) {
    case Q9X_EVOP_ANYSET: return bits != 0U;
    case Q9X_EVOP_ALLSET: return bits == mask;
    case Q9X_EVOP_ANYCLR: return bits != mask;
    case Q9X_EVOP_ALLCLR: return bits == 0U;
    case Q9X_EVOP_TSTSET:
        if (bits != 0U)
            return 0;
        ev_set_value(ev, (int32_t)((uint32_t)value | mask));
        *tstset = 1;
        return 1;
    case Q9X_EVOP_CHANGE:
        return bits != Q9X_PbGet32(block, Q9X_EV_PATTERN);
    default:                            /* WAIT, WAITR: value range */
        return value >= (int32_t)Q9X_PbGet32(block, Q9X_EV_MIN) &&
               value <= (int32_t)Q9X_PbGet32(block, Q9X_EV_MAX);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     wake_waiters
// Description:  Walk the queue of an event and release every waiter whose condition the current
//               value meets (only the first one unless all is set). A range waiter gets the value
//               and applies the wait increment.
// Parameter:    uint8_t *ev                      event record
//               int all                          non-zero: release every satisfied waiter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void wake_waiters(uint8_t *ev, int all)
{
    Q9X_Process *p = queue_first(ev);

    while (p != NULL) {
        Q9X_Process *next = p->wait_next;
        uint8_t *block = p->ev_block;
        int32_t before = ev_value(ev);
        uint32_t op = Q9X_PbGet16(block, Q9X_EV_OP) & ~(uint32_t)Q9X_EVOP_SEMA;

        if (condition_met(ev, block, &all)) {
            Q9X_PbPut32(block, Q9X_EV_VALUE, (uint32_t)before);
            if (op < Q9X_EVOP_ANYSET)
                ev_set_value(ev, sat_add(before,
                    (int16_t)Q9X_PbGet16(ev, Q9X_EVR_WINC)));
            if ((Q9X_PbGet16(ev, Q9X_EVR_FLAGS) & FLAG_SEMA) != 0U)
                Q9X_PbPut32(ev, Q9X_EVR_UOWNER, p->id);   /* P succeeded */
            release_waiter(ev, p);
            if (!all)
                return;
        }
        p = next;
    }
}

/* ---- operations ------------------------------------------------------------ */

//-------------------------------------------------------------------------------------------------
// Function:     op_create
// Description:  EV_CREAT: create a named event and link it once.
// Parameter:    uint8_t *block                   parameter block of the call
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t op_create(uint8_t *block)
{
    const char *name = (const char *)Q9X_PbGet32(block, Q9X_EV_CR_NAME);
    uint32_t length = name_length(name);
    uint32_t count = Q9X_PbGet32(event_table, 0U);
    uint32_t index;
    uint32_t seq;
    uint8_t *ev;
    char *copy;

    if (length == 0U)
        return Q9_ERR_BNAM;
    if (find_by_name(name) != NULL)
        return Q9_ERR_EVBUSY;
    if ((Q9X_PbGet16(block, Q9X_EV_CR_PERM) & PERM_MASK) == 0U)
        return Q9_ERR_PARAM;
    for (index = 1U; index <= count; ++index)
        if (((uint32_t)slot_entry(index) & 1U) != 0U)
            break;
    if (index > count)
        return Q9_ERR_MEMFUL;
    ev = Q9X_KAlloc(Q9X_EVR_SIZE + length + 1U);
    if (ev == NULL)
        return Q9_ERR_MEMFUL;

    copy = (char *)(ev + Q9X_EVR_SIZE);
    memcpy(copy, name, length + 1U);
    seq = Q9X_PbGet32(Q9X_g.os_globals, Q9X_OG_EVENT_SEQ) + 1U;
    if ((seq & ID_SEQ_MASK) == 0U)
        seq = 1U;
    Q9X_OsGlobalsPut32(Q9X_OG_EVENT_SEQ, seq);
    Q9X_PbPut32(ev, Q9X_EVR_ID, ((seq & ID_SEQ_MASK) << ID_SEQ_SHIFT) | index);
    Q9X_PbPut16(ev, Q9X_EVR_NAMSZ, (uint16_t)(length + 1U));
    Q9X_PbPut32(ev, Q9X_EVR_NAME, (uint32_t)copy);
    Q9X_PbPut16(ev, Q9X_EVR_LINK, 1U);
    Q9X_PbPut16(ev, Q9X_EVR_PERM, Q9X_PbGet16(block, Q9X_EV_CR_PERM));
    Q9X_PbPut32(ev, Q9X_EVR_OWNER, Q9X_g.sched.current->os_data != NULL
                ? Q9X_PbGet32(Q9X_g.sched.current->os_data, Q9X_PDA_USER) : 0U);
    Q9X_PbPut16(ev, Q9X_EVR_WINC, Q9X_PbGet16(block, Q9X_EV_CR_WINC));
    Q9X_PbPut16(ev, Q9X_EVR_SINC, Q9X_PbGet16(block, Q9X_EV_CR_SINC));
    Q9X_PbPut32(ev, Q9X_EVR_VALUE, Q9X_PbGet32(block, Q9X_EV_CR_VALUE));
    slot_set(index, (uint32_t)ev);
    Q9X_PbPut32(block, Q9X_EV_CR_ID, Q9X_PbGet32(ev, Q9X_EVR_ID));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     op_delete
// Description:  EV_DELET: remove an unused event; its waiters fail with QErr$EvntID.
// Parameter:    uint8_t *block                   parameter block of the call
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t op_delete(uint8_t *block)
{
    const char *name = (const char *)Q9X_PbGet32(block, Q9X_EV_DEL_NAME);
    uint8_t *ev;
    Q9X_Process *p;
    uint32_t size;

    if (name_length(name) == 0U)
        return Q9_ERR_BNAM;
    ev = find_by_name(name);
    if (ev == NULL)
        return Q9_ERR_EVNF;
    if (Q9X_PbGet16(ev, Q9X_EVR_LINK) != 0U)
        return Q9_ERR_EVBUSY;
    slot_set(Q9X_PbGet32(ev, Q9X_EVR_ID) & ID_INDEX_MASK, FREE_SLOT);
    while ((p = queue_first(ev)) != NULL) {
        Q9X_PbPut32(p->ev_block, Q9X_PB_ERROR, Q9_ERR_EVNTID);
        release_waiter(ev, p);
    }
    size = Q9X_EVR_SIZE + Q9X_PbGet16(ev, Q9X_EVR_NAMSZ);
    Q9X_PbPut32(ev, Q9X_EVR_ID, 0U);
    return Q9X_ArenaFree(&Q9X_g.arena, ev,
                         (size + Q9X_ARENA_GRANULE - 1U)
                         & ~(Q9X_ARENA_GRANULE - 1U));
}

//-------------------------------------------------------------------------------------------------
// Function:     op_info
// Description:  EV_INFO: copy the description of the first event at or after the given slot (20
//               bytes, then as much of the name as fits).
// Parameter:    uint8_t *block                   parameter block of the call
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t op_info(uint8_t *block)
{
    uint32_t index = Q9X_PbGet32(block, Q9X_EV_ID) & ID_INDEX_MASK;
    uint32_t size = Q9X_PbGet32(block, Q9X_EV_INFO_SIZE);
    uint8_t *buffer = (uint8_t *)Q9X_PbGet32(block, Q9X_EV_INFO_BUF);
    uint32_t count = Q9X_PbGet32(event_table, 0U);
    uint32_t namsz;
    uint8_t *ev = NULL;

    if (size < Q9X_EVINFO_NAME)
        return Q9_ERR_PARAM;
    if (index == 0U || buffer == NULL)
        return Q9_ERR_EVNTID;
    for (; index <= count; ++index) {
        ev = slot_entry(index);
        if (((uint32_t)ev & 1U) == 0U &&
            (Q9X_PbGet16(ev, Q9X_EVR_FLAGS) & FLAG_SEMA) == 0U)
            break;
    }
    if (index > count)
        return Q9_ERR_EVNTID;
    Q9X_PbPut32(buffer, Q9X_EVINFO_ID, Q9X_PbGet32(ev, Q9X_EVR_ID));
    Q9X_PbPut16(buffer, Q9X_EVINFO_LINK, Q9X_PbGet16(ev, Q9X_EVR_LINK));
    Q9X_PbPut16(buffer, Q9X_EVINFO_PERM, Q9X_PbGet16(ev, Q9X_EVR_PERM));
    Q9X_PbPut32(buffer, Q9X_EVINFO_OWNER, Q9X_PbGet32(ev, Q9X_EVR_OWNER));
    Q9X_PbPut16(buffer, Q9X_EVINFO_WINC, Q9X_PbGet16(ev, Q9X_EVR_WINC));
    Q9X_PbPut16(buffer, Q9X_EVINFO_SINC, Q9X_PbGet16(ev, Q9X_EVR_SINC));
    Q9X_PbPut32(buffer, Q9X_EVINFO_VALUE, Q9X_PbGet32(ev, Q9X_EVR_VALUE));
    namsz = Q9X_PbGet16(ev, Q9X_EVR_NAMSZ);
    if (namsz > size - Q9X_EVINFO_NAME)
        namsz = size - Q9X_EVINFO_NAME;
    memcpy(buffer + Q9X_EVINFO_NAME, (const void *)Q9X_PbGet32(ev, Q9X_EVR_NAME), namsz);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     op_range_wait
// Description:  Range wait (WAIT, WAITR after the bounds were made absolute).
// Parameter:    uint8_t *ev                      event record
//               uint8_t *block                   parameter block of the call
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t op_range_wait(uint8_t *ev, uint8_t *block)
{
    int32_t min = (int32_t)Q9X_PbGet32(block, Q9X_EV_MIN);
    int32_t max = (int32_t)Q9X_PbGet32(block, Q9X_EV_MAX);
    int32_t value = ev_value(ev);

    if (min > max)
        return Q9_ERR_EVPARM;
    Q9X_PbPut32(block, Q9X_EV_VALUE, (uint32_t)value);
    if (value >= min && value <= max) {
        ev_set_value(ev, sat_add(value, (int16_t)Q9X_PbGet16(ev, Q9X_EVR_WINC)));
        return Q9_ERR_OK;
    }
    return wait_here(ev, block);
}

//-------------------------------------------------------------------------------------------------
// Function:     op_try_wait
// Description:  EV_TRYWAIT: a range wait that never blocks.
// Parameter:    uint8_t *ev                      event record
//               uint8_t *block                   parameter block of the call
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t op_try_wait(uint8_t *ev, uint8_t *block)
{
    int32_t min = (int32_t)Q9X_PbGet32(block, Q9X_EV_MIN);
    int32_t max = (int32_t)Q9X_PbGet32(block, Q9X_EV_MAX);
    int32_t value = ev_value(ev);

    if (min > max)
        return Q9_ERR_EVPARM;
    Q9X_PbPut32(block, Q9X_EV_VALUE, (uint32_t)value);
    if (value < min || value > max)
        return Q9_ERR_EAGAIN;
    ev_set_value(ev, sat_add(value, (int16_t)Q9X_PbGet16(ev, Q9X_EVR_WINC)));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     usema_link_add
// Description:  Remember / forget a process's link to a usemaphore.
// Parameter:    Q9X_Process *p                   process
//               uint32_t id                      process ID
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void usema_link_add(Q9X_Process *p, uint32_t id)
{
    uint32_t i;

    for (i = 0U; i < Q9X_PROC_USEMA; ++i) {
        if (p->usema_links[i] == 0U) {
            p->usema_links[i] = id;
            return;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     usema_link_remove
// Description:  Forget the link of a process to a usemaphore.
// Parameter:    Q9X_Process *p                   process
//               uint32_t id                      process ID
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void usema_link_remove(Q9X_Process *p, uint32_t id)
{
    uint32_t i;

    for (i = 0U; i < Q9X_PROC_USEMA; ++i) {
        if (p->usema_links[i] == id) {
            p->usema_links[i] = 0U;
            return;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     usema_operation
// Description:  Operations on an existing usemaphore given by its ID (flag Q$Usema): P (WAIT), try
//               P (TRYWAIT), V (SIGNL), RESET and UNLNK.
// Parameter:    uint8_t *ev                      usemaphore record
//               uint32_t op                      operation without the flag
//               uint8_t *block                   caller's parameter block
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_PARAM (bounds not 1),
//                                                Q9_ERR_USRST, Q9_ERR_USNORST, Q9_ERR_EAGAIN or
//                                                Q9_ERR_UNKSVC.
//-------------------------------------------------------------------------------------------------
static uint32_t usema_operation(uint8_t *ev, uint32_t op, uint8_t *block)
{
    Q9X_Process *cur = Q9X_g.sched.current;
    uint16_t flags = Q9X_PbGet16(ev, Q9X_EVR_FLAGS);
    uint32_t error;

    if ((op == Q9X_EVOP_WAIT || op == Q9X_EVOP_TRYWAIT || op == Q9X_EVOP_RESET) &&
        (Q9X_PbGet32(block, Q9X_EV_MIN) != 1U ||
         Q9X_PbGet32(block, Q9X_EV_MAX) != 1U))
        return Q9_ERR_PARAM;
    switch (op) {
    case Q9X_EVOP_UNLNK:
        if (Q9X_PbGet16(ev, Q9X_EVR_LINK) != 0U)
            Q9X_PbPut16(ev, Q9X_EVR_LINK,
                        (uint16_t)(Q9X_PbGet16(ev, Q9X_EVR_LINK) - 1U));
        usema_link_remove(cur, Q9X_PbGet32(ev, Q9X_EVR_ID));
        return Q9_ERR_OK;
    case Q9X_EVOP_WAIT:
        if ((flags & FLAG_RESET) != 0U)
            return Q9_ERR_USRST;
        error = op_range_wait(ev, block);
        if (error == Q9_ERR_OK && cur->ev_record == NULL)
            Q9X_PbPut32(ev, Q9X_EVR_UOWNER, cur->id);  /* free: owned now */
        return error;
    case Q9X_EVOP_TRYWAIT:
        if ((flags & FLAG_RESET) != 0U)
            return Q9_ERR_USRST;
        error = op_try_wait(ev, block);
        if (error == Q9_ERR_OK)
            Q9X_PbPut32(ev, Q9X_EVR_UOWNER, cur->id);
        return error;
    case Q9X_EVOP_RESET:
        if ((flags & FLAG_RESET) == 0U)
            return Q9_ERR_USNORST;
        Q9X_PbPut16(ev, Q9X_EVR_FLAGS, (uint16_t)(flags & ~FLAG_RESET));
        Q9X_PbPut32(block, Q9X_EV_VALUE, Q9X_PbGet32(ev, Q9X_EVR_VALUE));
        ev_set_value(ev, sat_add(ev_value(ev),
                                 (int16_t)Q9X_PbGet16(ev, Q9X_EVR_WINC)));
        Q9X_PbPut32(ev, Q9X_EVR_UOWNER, cur->id);
        return Q9_ERR_OK;
    case Q9X_EVOP_SIGNL: {
        int32_t old = ev_value(ev);

        Q9X_PbPut32(ev, Q9X_EVR_UOWNER, 0U);
        ev_set_value(ev, sat_add(old, (int16_t)Q9X_PbGet16(ev, Q9X_EVR_SINC)));
        Q9X_PbPut32(block, Q9X_EV_VALUE, (uint32_t)old);
        wake_waiters(ev, 0);
        return Q9_ERR_OK;
    }
    default:
        return Q9_ERR_UNKSVC;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     op_bit_wait
// Description:  Bit wait (ANYSET .. CHANGE): satisfied at once or queued.
// Parameter:    uint8_t *ev                      event record
//               uint8_t *block                   parameter block of the call
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t op_bit_wait(uint8_t *ev, uint8_t *block)
{
    int all = 0;

    Q9X_PbPut32(block, Q9X_EV_VALUE, Q9X_PbGet32(ev, Q9X_EVR_VALUE));
    if (condition_met(ev, block, &all)) {
        if (all)                        /* TSTSET changed the value */
            wake_waiters(ev, 1);
        return Q9_ERR_OK;
    }
    return wait_here(ev, block);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_EventService
// Description:  Q$Event: dispatch on the operation code in the block.
// Parameter:    uint8_t *block                   parameter block (Q9X_EV_*)
//               void *context                    unused
// Return:       uint32_t                         Error code of the operation.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_EventService(uint8_t *block, void *context)
{
    uint32_t code = Q9X_PbGet16(block, Q9X_EV_OP);
    uint32_t op = code & ~(uint32_t)Q9X_EVOP_SEMA;
    uint16_t sema = (code & Q9X_EVOP_SEMA) != 0U ? FLAG_SEMA : 0U;
    Q9X_Process *cur = Q9X_g.sched.current;
    uint8_t *ev;
    int32_t old;
    uint32_t error;

    (void)context;
    if (event_table == NULL)
        return Q9_ERR_UNKSVC;
    /* Events accept every code up to TRYWAIT; usemaphores only link,
     * unlink, create, delete, P (WAIT), V (SIGNL), try P and reset. */
    if (sema == 0U ? op > Q9X_EVOP_TRYWAIT
                   : (op != Q9X_EVOP_LINK && op != Q9X_EVOP_UNLNK &&
                      op != Q9X_EVOP_CREAT && op != Q9X_EVOP_DELET &&
                      op != Q9X_EVOP_WAIT && op != Q9X_EVOP_SIGNL &&
                      op != Q9X_EVOP_TRYWAIT && op != Q9X_EVOP_RESET))
        return Q9_ERR_UNKSVC;

    switch (op) {
    case Q9X_EVOP_CREAT:
        /* A usemaphore is binary: wait -1, signal +1, start value 0 or 1. */
        if (sema != 0U &&
            ((int16_t)Q9X_PbGet16(block, Q9X_EV_CR_WINC) != -1 ||
             (int16_t)Q9X_PbGet16(block, Q9X_EV_CR_SINC) != 1 ||
             Q9X_PbGet32(block, Q9X_EV_CR_VALUE) > 1U))
            return Q9_ERR_EVPARM;
        error = op_create(block);
        if (error == Q9_ERR_OK && sema != 0U) {
            ev = find_by_id(Q9X_PbGet32(block, Q9X_EV_CR_ID));
            Q9X_PbPut16(ev, Q9X_EVR_FLAGS, FLAG_SEMA);
            /* Value 0: created released and taken by the creator. */
            Q9X_PbPut32(ev, Q9X_EVR_UOWNER,
                        Q9X_PbGet32(ev, Q9X_EVR_VALUE) == 0U ? cur->id : 0U);
            usema_link_add(cur, Q9X_PbGet32(ev, Q9X_EVR_ID));
        }
        return error;
    case Q9X_EVOP_DELET:
        ev = find_by_name((const char *)Q9X_PbGet32(block, Q9X_EV_DEL_NAME));
        if (ev != NULL &&
            (Q9X_PbGet16(ev, Q9X_EVR_FLAGS) & FLAG_SEMA) != sema)
            return Q9_ERR_EVNF;
        return op_delete(block);
    case Q9X_EVOP_INFO:
        return op_info(block);
    case Q9X_EVOP_LINK: {
        const char *name = (const char *)Q9X_PbGet32(block, Q9X_EV_LINK_NAME);

        if (name_length(name) == 0U)
            return Q9_ERR_BNAM;
        ev = find_by_name(name);
        if (ev == NULL || (Q9X_PbGet16(ev, Q9X_EVR_FLAGS) & FLAG_SEMA) != sema)
            return Q9_ERR_EVNF;
        /* The link count saturates instead of wrapping to 0. */
        if (Q9X_PbGet16(ev, Q9X_EVR_LINK) != LINK_MAX)
            Q9X_PbPut16(ev, Q9X_EVR_LINK,
                        (uint16_t)(Q9X_PbGet16(ev, Q9X_EVR_LINK) + 1U));
        if (sema != 0U)
            usema_link_add(cur, Q9X_PbGet32(ev, Q9X_EVR_ID));
        Q9X_PbPut32(block, Q9X_EV_ID, Q9X_PbGet32(ev, Q9X_EVR_ID));
        return Q9_ERR_OK;
    }
    default:
        break;
    }

    /* Everything else works on an event given by its ID; the flag must
     * match the kind of event. */
    ev = find_by_id(Q9X_PbGet32(block, Q9X_EV_ID));
    if (ev == NULL || (Q9X_PbGet16(ev, Q9X_EVR_FLAGS) & FLAG_SEMA) != sema)
        return Q9_ERR_EVNTID;
    if (sema != 0U)
        return usema_operation(ev, op, block);
    /* The value operations report the previous value in the block, except
     * SETR, which reports the new one. */
    old = ev_value(ev);
    switch (op) {
    case Q9X_EVOP_TRYWAIT:
        return op_try_wait(ev, block);
    case Q9X_EVOP_UNLNK:
        if (Q9X_PbGet16(ev, Q9X_EVR_LINK) != 0U)
            Q9X_PbPut16(ev, Q9X_EVR_LINK,
                        (uint16_t)(Q9X_PbGet16(ev, Q9X_EVR_LINK) - 1U));
        return Q9_ERR_OK;
    case Q9X_EVOP_WAIT:
        return op_range_wait(ev, block);
    case Q9X_EVOP_WAITR:
        Q9X_PbPut32(block, Q9X_EV_MIN, (uint32_t)sat_add(old,
                    (int32_t)Q9X_PbGet32(block, Q9X_EV_MIN)));
        Q9X_PbPut32(block, Q9X_EV_MAX, (uint32_t)sat_add(old,
                    (int32_t)Q9X_PbGet32(block, Q9X_EV_MAX)));
        return op_range_wait(ev, block);
    case Q9X_EVOP_READ:
        Q9X_PbPut32(block, Q9X_EV_VALUE, (uint32_t)old);
        return Q9_ERR_OK;
    case Q9X_EVOP_SIGNL:
        ev_set_value(ev, sat_add(old, (int16_t)Q9X_PbGet16(ev, Q9X_EVR_SINC)));
        Q9X_PbPut32(block, Q9X_EV_VALUE, (uint32_t)old);
        wake_waiters(ev, Q9X_PbGet32(block, Q9X_EV_ACTV) != 0U);
        return Q9_ERR_OK;
    case Q9X_EVOP_PULSE:
        /* Set the value only for the wake-up, then restore it. */
        ev_set_value(ev, (int32_t)Q9X_PbGet32(block, Q9X_EV_VALUE));
        wake_waiters(ev, Q9X_PbGet32(block, Q9X_EV_ACTV) != 0U);
        ev_set_value(ev, old);
        Q9X_PbPut32(block, Q9X_EV_VALUE, (uint32_t)old);
        return Q9_ERR_OK;
    case Q9X_EVOP_SET:
        ev_set_value(ev, (int32_t)Q9X_PbGet32(block, Q9X_EV_VALUE));
        Q9X_PbPut32(block, Q9X_EV_VALUE, (uint32_t)old);
        wake_waiters(ev, Q9X_PbGet32(block, Q9X_EV_ACTV) != 0U);
        return Q9_ERR_OK;
    case Q9X_EVOP_SETR: {
        int32_t sum = sat_add(old, (int32_t)Q9X_PbGet32(block, Q9X_EV_VALUE));

        ev_set_value(ev, sum);
        Q9X_PbPut32(block, Q9X_EV_VALUE, (uint32_t)sum);
        wake_waiters(ev, Q9X_PbGet32(block, Q9X_EV_ACTV) != 0U);
        return Q9_ERR_OK;
    }
    case Q9X_EVOP_SETOR:
    case Q9X_EVOP_SETAND:
    case Q9X_EVOP_SETXOR: {
        uint32_t mask = Q9X_PbGet32(block, Q9X_EV_SMASK);
        uint32_t value = (uint32_t)old;

        Q9X_PbPut32(block, Q9X_EV_VALUE, value);
        value = op == Q9X_EVOP_SETOR ? (value | mask)
              : op == Q9X_EVOP_SETAND ? (value & mask) : (value ^ mask);
        ev_set_value(ev, (int32_t)value);
        wake_waiters(ev, Q9X_PbGet32(block, Q9X_EV_SACTV) != 0U);
        return Q9_ERR_OK;
    }
    default:                            /* ANYSET .. CHANGE */
        return op_bit_wait(ev, block);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_EventInit
// Description:  Allocate the event table (slot count, then one entry per slot; odd entries are
//               free) and publish it in the system globals. The size comes from the init module;
//               without one EVENT_SLOTS.
// Parameter:    void                             no parameter
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_MEMFUL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_EventInit(void)
{
    uint32_t slots = Q9X_g.init.events;
    uint32_t i;

    if (slots < EVENT_SLOTS_MIN)
        slots = slots == 0U ? EVENT_SLOTS : EVENT_SLOTS_MIN;
    event_table = Q9X_KAlloc(4U * (slots + 1U));
    if (event_table == NULL)
        return Q9_ERR_MEMFUL;
    Q9X_PbPut32(event_table, 0U, slots);
    for (i = 1U; i <= slots; ++i)
        slot_set(i, FREE_SLOT);
    Q9X_OsGlobalsPut32(Q9X_OG_EVENT_TABLE, (uint32_t)event_table);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_EventAbort
// Description:  A signal ends the event wait of a process: it leaves the queue, its call fails
//               with Q9_ERR_USIGP and reports the signal.
// Parameter:    Q9X_Process *process             process
//               uint32_t signal                  signal code
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_EventAbort(Q9X_Process *process, uint32_t signal)
{
    uint8_t *ev = process->ev_record;

    if (ev == NULL)
        return;
    Q9X_PbPut32(process->ev_block, Q9X_PB_ERROR, Q9_ERR_USIGP);
    Q9X_PbPut32(process->ev_block, Q9X_EV_SIGNAL, signal);
    release_waiter(ev, process);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_EventWake
// Description:  Q$Aproc or the wake-up signal end the event wait of a process: it leaves the queue
//               and its call succeeds.
// Parameter:    Q9X_Process *process             process
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_EventWake(Q9X_Process *process)
{
    uint8_t *ev = process->ev_record;

    if (ev == NULL)
        return;
    Q9X_PbPut32(process->ev_block, Q9X_PB_ERROR, Q9_ERR_OK);
    release_waiter(ev, process);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_EventProcessEnd
// Description:  End of a process: its usemaphores are released and marked as needing a reset
//               (their waiters fail with QErr$USRst), and its links to usemaphores are dropped.
//               Ordinary events stay linked.
// Parameter:    Q9X_Process *process             process
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_EventProcessEnd(Q9X_Process *process)
{
    uint32_t count;
    uint32_t i;

    if (event_table == NULL)
        return;
    count = Q9X_PbGet32(event_table, 0U);
    for (i = 1U; i <= count; ++i) {
        uint8_t *ev = slot_entry(i);
        Q9X_Process *p;

        if (((uint32_t)ev & 1U) != 0U ||
            (Q9X_PbGet16(ev, Q9X_EVR_FLAGS) & FLAG_SEMA) == 0U ||
            Q9X_PbGet32(ev, Q9X_EVR_UOWNER) != process->id)
            continue;
        /* Owned usemaphore: released, needs a reset; its waiters fail. */
        Q9X_PbPut16(ev, Q9X_EVR_FLAGS, FLAG_SEMA | FLAG_RESET);
        Q9X_PbPut32(ev, Q9X_EVR_UOWNER, 0U);
        while ((p = queue_first(ev)) != NULL) {
            Q9X_PbPut32(p->ev_block, Q9X_PB_ERROR, Q9_ERR_USRST);
            release_waiter(ev, p);
        }
        ev_set_value(ev, sat_add(ev_value(ev),
                                 (int16_t)Q9X_PbGet16(ev, Q9X_EVR_SINC)));
    }
    for (i = 0U; i < Q9X_PROC_USEMA; ++i) {
        uint8_t *ev = process->usema_links[i] != 0U
            ? find_by_id(process->usema_links[i]) : NULL;

        if (ev != NULL && Q9X_PbGet16(ev, Q9X_EVR_LINK) != 0U)
            Q9X_PbPut16(ev, Q9X_EVR_LINK,
                        (uint16_t)(Q9X_PbGet16(ev, Q9X_EVR_LINK) - 1U));
        process->usema_links[i] = 0U;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_EventForget
// Description:  Take a terminated process out of any event queue.
// Parameter:    Q9X_Process *process             process
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_EventForget(Q9X_Process *process)
{
    if (process->ev_record == NULL)
        return;
    queue_remove(process->ev_record, process);
    process->ev_record = NULL;
    process->ev_block = NULL;
}
