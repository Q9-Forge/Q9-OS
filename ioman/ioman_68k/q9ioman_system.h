//-------------------------------------------------------------------------------------------------
// File:         q9ioman_system.h
//
// Description:  Resident manager instance of the Q9 I/O manager module with its static path
//               table.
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

#ifndef Q9IOMAN_SYSTEM_H
#define Q9IOMAN_SYSTEM_H

#include "q9ioman.h"

#ifndef Q9IOMAN_SYSTEM_PATH_CAPACITY
#define Q9IOMAN_SYSTEM_PATH_CAPACITY 32     // path slots of the resident manager
#endif

Q9IOMAN_Status q9ioman_system_init(void);
Q9IOMAN_Manager *q9ioman_system_manager(void);

#endif
