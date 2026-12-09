//-------------------------------------------------------------------------------------------------
// File:         q9x86_alarm.h
//
// Description:  Alarms (Q$Alarm): signals to a process (user state) or routines of system modules
//               (system state) after a time, cyclically or at an absolute time.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_ALARM_H
#define Q9X86_ALARM_H

#include "q9x86_port.h"

/* Install Q$Alarm in both dispatch tables. */
void Q9X_AlarmInstall(void);

/* Clock tick: run the alarms that are due (interrupt level). */
void Q9X_AlarmTick(Q9X_TrapFrame *frame);

/* Delete every alarm of a process that ends. */
void Q9X_AlarmForget(uint16_t process_id);

#endif /* Q9X86_ALARM_H */
