//-------------------------------------------------------------------------------------------------
// File:         q9klock.S
//
// Description:  Test module "q9klock" (user state): q9lock built for the kernel lock
//               (Q$Acqlk/Q$Rellk) that q9sysmod offers as service 0xE0 operations 5 and 6.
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

#define Q9_KERNEL_LOCK
#include "q9lock.S"
