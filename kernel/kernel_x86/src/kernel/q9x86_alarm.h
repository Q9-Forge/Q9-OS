/*
 * File:        q9x86_alarm.h
 * Description: Alarms (Q$Alarm): signals to a process (user state) or
 *              routines of system modules (system state) after a time,
 *              cyclically or at an absolute time.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-15
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-15  fbl   Initial version.
 */

#ifndef Q9X86_ALARM_H
#define Q9X86_ALARM_H

#include "q9x86_cpu.h"

/* Install Q$Alarm in both dispatch tables. */
void Q9X_AlarmInstall(void);

/* Clock tick: run the alarms that are due (interrupt level). */
void Q9X_AlarmTick(Q9X_TrapFrame *frame);

/* Delete every alarm of a process that ends. */
void Q9X_AlarmForget(uint16_t process_id);

#endif /* Q9X86_ALARM_H */
