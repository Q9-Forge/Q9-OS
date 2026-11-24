//-------------------------------------------------------------------------------------------------
// File:         q9ilock.S
//
// Description:  Test module "q9ilock" (user state): q9lock built for q9sysmod's I/O-manager-like
//               test lock, whose service then calls the kernel (Q$Sleep, Q$Send) with INT 0xFF
//               from system state (service 0xE0 operations 8 and 9), the way RBF and disk drivers
//               do. The sleep must leave the CPU in the middle of q9sysmod's service.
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

#define Q9_INT_LOCK
#include "q9lock.S"
