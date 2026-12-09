//-------------------------------------------------------------------------------------------------
// File:         q9x86_event.h
//
// Description:  Q9 events (Q$Event): event table in the system globals, event records, waiting and
//               waking processes.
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
// 26-11-25| 0.11| Comments: error names instead of numbers, named offsets, wording         | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_EVENT_H
#define Q9X86_EVENT_H

#include <stdint.h>

#include "q9x86_proc.h"

/*
 * Event record in the Q9 layout (packed to 2 bytes,
 * followed by the name). Our own use of the queue fields: first and
 * last waiting process (Q9X_Process pointers).
 */
#define Q9X_EVR_ID        0x00U     /* u32 event ID: sequence << 16 | slot */
#define Q9X_EVR_NAMSZ     0x04U     /* u16 bytes allocated for the name */
#define Q9X_EVR_NAME      0x06U     /* u32 name pointer */
#define Q9X_EVR_LINK      0x0AU     /* u16 use count */
#define Q9X_EVR_PERM      0x0CU     /* u16 permissions */
#define Q9X_EVR_OWNER     0x0EU     /* u32 owner group.user */
#define Q9X_EVR_WINC      0x12U     /* i16 wait increment */
#define Q9X_EVR_SINC      0x14U     /* i16 signal increment */
#define Q9X_EVR_VALUE     0x16U     /* i32 current value */
#define Q9X_EVR_QFIRST    0x1AU     /* first waiting process */
#define Q9X_EVR_QLAST     0x1EU     /* last waiting process */
#define Q9X_EVR_FLAGS     0x2AU     /* u16 flags (bit 0: usemaphore, bit 1:
                                       usemaphore needs a reset) */
#define Q9X_EVR_UOWNER    0x2CU     /* u32 process owning the usemaphore, 0 =
                                       free */
#define Q9X_EVR_SIZE      0x38U     /* size without the name */

/* Allocate the event table and publish it at Q9X_OG_EVENT_TABLE. */
uint32_t Q9X_EventInit(void);

/* Q$Event service (user and system state). */
uint32_t Q9X_EventService(uint8_t *block, void *context);

/* A signal ends the event wait of a process: it leaves the queue, its
 * call fails with Q9_ERR_USIGP and reports the signal. */
void Q9X_EventAbort(Q9X_Process *process, uint32_t signal);

/* Q$Aproc or the wake-up signal end the event wait of a process: it
 * leaves the queue and its call succeeds. */
void Q9X_EventWake(Q9X_Process *process);

/* Take a terminated process out of any event queue. */
void Q9X_EventForget(Q9X_Process *process);

/* End of a process: its usemaphores are released and marked as needing a
 * reset (their waiters fail with QErr$USRst), and its links to usemaphores
 * are dropped. Ordinary events stay linked. */
void Q9X_EventProcessEnd(Q9X_Process *process);

#endif /* Q9X86_EVENT_H */
