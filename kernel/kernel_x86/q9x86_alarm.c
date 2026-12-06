//-------------------------------------------------------------------------------------------------
// File:         q9x86_alarm.c
//
// Description:  Alarms (Q$Alarm). An alarm is a record in system memory whose address is the alarm
//               ID (the record starts with a check word and the owner). Timed alarms wait in a
//               list sorted by tick, alarms at an absolute time in a list sorted by second. The
//               clock tick runs every alarm that is due: a user-state alarm sends its signal to
//               the owner, a system-state alarm calls its routine with EAX = data and EBX = system
//               globals. Cyclic alarms are put back, all others are freed.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-12-06| 0.11| Delegate 1/256 s interval conversion to kernel_common/q9k_time           | gud
// 26-12-06| 0.12| Delegate wrap-safe deadline check to kernel_common/q9k_alarm             | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_alarm.h"
#include "q9x86_errno.h"
#include "q9x86_string.h"
#include "q9x86_svcnum.h"
#include "q9x86_sysglob.h"
#include "q9x86_task.h"
#include "../kernel_common/q9k_time.h"
#include "../kernel_common/q9k_alarm.h"

#define KERNEL_SERVICE_TAG 0x51395356U  /* same tag as in q9x86_svc.c */

/* Alarm record (layout fixed by the Q9 interface). */
#define AL_CHECK       0x00U    /* u32 check word while the alarm exists */
#define AL_OWNER       0x04U    /* u32 owning process ID */
#define AL_NEXT        0x10U    /* u32 next record in its time list */
#define AL_CYCLE       0x20U    /* u32 cycle in ticks, 0 = once */
#define AL_DUE         0x24U    /* u32 due tick (or second, absolute) */
#define AL_FLAGS       0x28U    /* u32 flags of the system caller */
#define AL_ROUTINE     0x2CU    /* u32 routine (system) */
#define AL_DATA        0x30U    /* u32 data for the routine (system) */
#define AL_SIGNAL      0x34U    /* u32 signal to send (user) */
#define AL_KIND        0x38U    /* u32 AK_* */
#define AL_SIZE        0x40U

#define AL_CHECK_WORD  0xAFAFAFAFU

#define AK_USER        1U       /* send a signal */
#define AK_SYSTEM      2U       /* call a routine */
#define AK_ABSOLUTE    4U       /* due time in seconds */

#define TIME_256THS    0x80000000U  /* time in 1/256 s instead of ticks */

/* Q$Alarm operations. */
#define OP_DELETE      0U
#define OP_SET         1U
#define OP_CYCLE       2U
#define OP_ATIME       3U
#define OP_RESET       4U

static uint8_t *tick_list;      /* timed alarms, sorted by due tick */
static uint8_t *second_list;    /* absolute alarms, sorted by second */

//-------------------------------------------------------------------------------------------------
// Function:     now_seconds
// Description:  Current second and tick counters.
// Parameter:    void                             no parameter
// Return:       uint32_t                         system time in seconds
//-------------------------------------------------------------------------------------------------
static uint32_t now_seconds(void)
{
    return Q9X_g.os_globals != NULL
        ? Q9X_PbGet32(Q9X_g.os_globals, Q9X_OG_SECONDS) : 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     ticks_per_second
// Description:  Clock ticks per second of the running system.
// Parameter:    void                             no parameter
// Return:       uint32_t                         ticks per second
//-------------------------------------------------------------------------------------------------
static uint32_t ticks_per_second(void)
{
    return Q9X_g.os_globals != NULL
        ? Q9X_PbGet16(Q9X_g.os_globals, Q9X_OG_TICKS_SEC) : 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     to_ticks
// Description:  Time of the block in ticks (bit 31: 1/256 seconds).
// Parameter:    uint32_t time                    time of the block
// Return:       uint32_t                         time in clock ticks
//-------------------------------------------------------------------------------------------------
static uint32_t to_ticks(uint32_t time)
{
    return q9k_time_interval_to_ticks_floor(time, ticks_per_second());
}

//-------------------------------------------------------------------------------------------------
// Function:     list_insert
// Description:  Insert a record into a list sorted by AL_DUE (after equal ones).
// Parameter:    uint8_t **list                   head of the list
//               uint8_t *alarm                   alarm record
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void list_insert(uint8_t **list, uint8_t *alarm)
{
    uint32_t due = Q9X_PbGet32(alarm, AL_DUE);

    while (*list != NULL && q9k_alarm_deadline_due(Q9X_PbGet32(*list, AL_DUE), due))
        list = (uint8_t **)(*list + AL_NEXT);
    Q9X_PbPut32(alarm, AL_NEXT, (uint32_t)*list);
    *list = alarm;
}

//-------------------------------------------------------------------------------------------------
// Function:     list_remove
// Description:  Remove a record from a list; 1 when it was found there.
// Parameter:    uint8_t **list                   head of the list
//               const uint8_t *alarm             alarm record
// Return:       int                              1 when found and removed, else 0
//-------------------------------------------------------------------------------------------------
static int list_remove(uint8_t **list, const uint8_t *alarm)
{
    while (*list != NULL) {
        if (*list == alarm) {
            *list = (uint8_t *)Q9X_PbGet32(alarm, AL_NEXT);
            return 1;
        }
        list = (uint8_t **)(*list + AL_NEXT);
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     schedule
// Description:  Put an alarm into the list its kind belongs to.
// Parameter:    uint8_t *alarm                   alarm record
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void schedule(uint8_t *alarm)
{
    if ((Q9X_PbGet32(alarm, AL_KIND) & AK_ABSOLUTE) != 0U)
        list_insert(&second_list, alarm);
    else
        list_insert(&tick_list, alarm);
}

//-------------------------------------------------------------------------------------------------
// Function:     destroy
// Description:  Take an alarm out of its list and free it.
// Parameter:    uint8_t *alarm                   alarm record
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void destroy(uint8_t *alarm)
{
    if (!list_remove(&tick_list, alarm))
        (void)list_remove(&second_list, alarm);
    Q9X_PbPut32(alarm, AL_CHECK, 0U);
    (void)Q9X_ArenaFree(&Q9X_g.arena, alarm, AL_SIZE);
}

//-------------------------------------------------------------------------------------------------
// Function:     lookup
// Description:  The record behind an alarm ID when it exists and the caller may use it (its owner,
//               or the system process); NULL otherwise.
// Parameter:    uint32_t id                      process ID
// Return:       uint8_t *                        alarm record or NULL
//-------------------------------------------------------------------------------------------------
static uint8_t *lookup(uint32_t id)
{
    uint8_t *alarm = (uint8_t *)id;
    uint32_t caller = Q9X_g.sched.current->id;

    if (alarm == NULL || id < 0x1000U ||
        Q9X_PbGet32(alarm, AL_CHECK) != AL_CHECK_WORD)
        return NULL;
    if (Q9X_PbGet32(alarm, AL_OWNER) != caller && caller != 1U)
        return NULL;
    return alarm;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_AlarmForget
// Description:  Delete every alarm of a process that ends.
// Parameter:    uint16_t process_id              process ID
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_AlarmForget(uint16_t process_id)
{
    uint8_t **lists[2] = { &tick_list, &second_list };
    uint32_t i;

    for (i = 0U; i < 2U; ++i) {
        uint8_t *alarm = *lists[i];

        while (alarm != NULL) {
            uint8_t *next = (uint8_t *)Q9X_PbGet32(alarm, AL_NEXT);

            if (Q9X_PbGet32(alarm, AL_OWNER) == process_id)
                destroy(alarm);
            alarm = next;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     fire
// Description:  Run one alarm that is due: signal or routine. A cyclic alarm is put back one cycle
//               later, any other is freed.
// Parameter:    uint8_t *alarm                   record, already taken out of its list
//               Q9X_TrapFrame *frame             interrupted register frame
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void fire(uint8_t *alarm, Q9X_TrapFrame *frame)
{
    uint32_t kind = Q9X_PbGet32(alarm, AL_KIND);
    uint32_t cycle = Q9X_PbGet32(alarm, AL_CYCLE);

    if (cycle != 0U) {
        Q9X_PbPut32(alarm, AL_DUE, Q9X_PbGet32(alarm, AL_DUE) + cycle);
        schedule(alarm);
    }
    if ((kind & AK_USER) != 0U)
        (void)Q9X_TaskSend((uint16_t)Q9X_PbGet32(alarm, AL_OWNER),
                           Q9X_PbGet32(alarm, AL_SIGNAL), frame);
    else
        (void)Q9X_NativeIrq(Q9X_PbGet32(alarm, AL_ROUTINE),
                            (uint32_t)Q9X_g.os_globals,
                            Q9X_PbGet32(alarm, AL_DATA), frame, 0U);
    if (cycle == 0U && Q9X_PbGet32(alarm, AL_CHECK) == AL_CHECK_WORD) {
        Q9X_PbPut32(alarm, AL_CHECK, 0U);
        (void)Q9X_ArenaFree(&Q9X_g.arena, alarm, AL_SIZE);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_AlarmTick
// Description:  Clock tick: run the alarms that are due (interrupt level).
// Parameter:    Q9X_TrapFrame *frame             register frame
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_AlarmTick(Q9X_TrapFrame *frame)
{
    uint32_t ticks = Q9X_g.sched.ticks;
    uint32_t seconds = now_seconds();

    while (tick_list != NULL &&
           q9k_alarm_deadline_due(Q9X_PbGet32(tick_list, AL_DUE), ticks)) {
        uint8_t *alarm = tick_list;

        tick_list = (uint8_t *)Q9X_PbGet32(alarm, AL_NEXT);
        fire(alarm, frame);
    }
    while (second_list != NULL &&
           Q9X_PbGet32(second_list, AL_DUE) <= seconds) {
        uint8_t *alarm = second_list;

        second_list = (uint8_t *)Q9X_PbGet32(alarm, AL_NEXT);
        fire(alarm, frame);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     alarm_service
// Description:  Common part of Q$Alarm for both caller states.
// Parameter:    uint8_t *block                   parameter block (Q9X_ALARM_*)
//               uint32_t kind                    AK_USER (signal) or AK_SYSTEM (routine)
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_PARAM (bad ID or time),
//                                                Q9_ERR_MEMFUL, Q9_ERR_UNKSVC (unknown operation),
//                                                Q9_ERR_NOCLK (no clock).
//-------------------------------------------------------------------------------------------------
static uint32_t alarm_service(uint8_t *block, uint32_t kind)
{
    uint16_t op = Q9X_PbGet16(block, Q9X_ALARM_CODE);
    uint32_t time = Q9X_PbGet32(block, Q9X_ALARM_TIME);
    uint32_t id = Q9X_PbGet32(block, Q9X_ALARM_ID);
    uint8_t *alarm;
    size_t size = AL_SIZE;
    void *memory = NULL;
    uint32_t ticks;
    uint32_t error;

    if (op == OP_DELETE) {
        if (id == 0U) {                 /* ID 0: every alarm of the caller */
            Q9X_AlarmForget(Q9X_g.sched.current->id);
            return Q9_ERR_OK;
        }
        alarm = lookup(id);
        if (alarm == NULL)
            return Q9_ERR_PARAM;
        destroy(alarm);
        return Q9_ERR_OK;
    }
    if (op > OP_RESET)
        return Q9_ERR_UNKSVC;
    if (ticks_per_second() == 0U)
        return Q9_ERR_NOCLK;
    if (op == OP_ATIME && time < now_seconds())
        return Q9_ERR_PARAM;

    // An absolute alarm keeps its time in seconds (second list); all others count ticks.
    ticks = op == OP_ATIME ? time : to_ticks(time);
    if (op == OP_RESET) {
        // Re-arm an existing alarm: take it off its list, keep absolute/relative.
        alarm = lookup(id);
        if (alarm == NULL)
            return Q9_ERR_PARAM;
        if (!list_remove(&tick_list, alarm))
            (void)list_remove(&second_list, alarm);
        kind |= Q9X_PbGet32(alarm, AL_KIND) & AK_ABSOLUTE;
    } else {
        error = Q9X_ArenaAlloc(&Q9X_g.arena, &size, &memory);
        if (error != Q9_ERR_OK)
            return error;
        alarm = (uint8_t *)memory;
        memset(alarm, 0, AL_SIZE);
        Q9X_PbPut32(alarm, AL_CHECK, AL_CHECK_WORD);
        Q9X_PbPut32(alarm, AL_OWNER, Q9X_g.sched.current->id);
        if (op == OP_CYCLE)
            Q9X_PbPut32(alarm, AL_CYCLE, 1U);       /* set below */
        if (op == OP_ATIME)
            kind |= AK_ABSOLUTE;
    }

    /* A cyclic alarm needs a cycle of at least two ticks. */
    if (Q9X_PbGet32(alarm, AL_CYCLE) != 0U && (kind & AK_ABSOLUTE) == 0U) {
        if (ticks == 0U) {
            if (op != OP_RESET)
                (void)Q9X_ArenaFree(&Q9X_g.arena, alarm, AL_SIZE);
            else
                destroy(alarm);
            return Q9_ERR_PARAM;
        }
        if (ticks == 1U)
            ticks = 2U;
        Q9X_PbPut32(alarm, AL_CYCLE, ticks);
    }
    Q9X_PbPut32(alarm, AL_KIND, kind);
    if ((kind & AK_USER) != 0U) {
        Q9X_PbPut32(alarm, AL_SIGNAL, Q9X_PbGet32(block, Q9X_ALARM_SIGNAL));
    } else {
        Q9X_PbPut32(alarm, AL_FLAGS, Q9X_PbGet32(block, Q9X_ALARM_FLAGS));
        Q9X_PbPut32(alarm, AL_ROUTINE, Q9X_PbGet32(block, Q9X_ALARM_ROUTINE));
        Q9X_PbPut32(alarm, AL_DATA, Q9X_PbGet32(block, Q9X_ALARM_DATA));
    }
    Q9X_PbPut32(alarm, AL_DUE, (kind & AK_ABSOLUTE) != 0U
                ? ticks : Q9X_g.sched.ticks + ticks);
    schedule(alarm);
    Q9X_PbPut32(block, Q9X_ALARM_ID, (uint32_t)alarm);  /* the ID is the record address */
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_alarm_user
// Description:  Q$Alarm from user state: the alarm sends a signal.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_alarm_user(uint8_t *block, void *context)
{
    (void)context;
    return alarm_service(block, AK_USER);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_alarm_system
// Description:  Q$Alarm from system state: the alarm calls a routine.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_alarm_system(uint8_t *block, void *context)
{
    (void)context;
    return alarm_service(block, AK_SYSTEM);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_AlarmInstall
// Description:  Install Q$Alarm in both dispatch tables.
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_AlarmInstall(void)
{
    (void)Q9X_SvcSet(&Q9X_g.svc, Q9X_SVC_USER, Q9_SVC_ALARM,
                     (uint32_t)svc_alarm_user, 0U, KERNEL_SERVICE_TAG,
                     Q9X_SVC_EDITION, Q9X_SVC_EDITION);
    (void)Q9X_SvcSet(&Q9X_g.svc, Q9X_SVC_SYSTEM, Q9_SVC_ALARM,
                     (uint32_t)svc_alarm_system, 0U, KERNEL_SERVICE_TAG,
                     Q9X_SVC_EDITION, Q9X_SVC_EDITION);
}
