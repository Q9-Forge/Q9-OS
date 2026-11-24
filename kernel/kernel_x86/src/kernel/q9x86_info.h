//-------------------------------------------------------------------------------------------------
// File:         q9x86_info.h
//
// Description:  Information and cache services used by utilities such as procs, mfree and irqs
//               (Q$Gprdbt, Q$Gprdsc, Q$Gblkmp, Q$Modaddr, Q$Suser, Q$Sysid, Q$Cctl).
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

#ifndef Q9X86_INFO_H
#define Q9X86_INFO_H

/* Install the information services in both dispatch tables. */
void Q9X_InfoInstall(void);

#endif /* Q9X86_INFO_H */
