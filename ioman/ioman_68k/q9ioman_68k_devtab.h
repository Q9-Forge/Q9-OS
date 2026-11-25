//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_devtab.h
//
// Description:  Device table of the 68k I/O manager with attach and detach. The first attach
//               of a device binds its modules, allocates the driver's static storage and calls
//               the driver's init entry; later attaches only count users. The last detach calls
//               the driver's term entry and gives storage and links back.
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

#ifndef Q9IOMAN_68K_DEVTAB_H
#define Q9IOMAN_68K_DEVTAB_H

#include "q9ioman_68k_bind.h"

#define Q9IOMAN_DEV_FREE      0
#define Q9IOMAN_DEV_PREPARING 1     // reserved, driver init or term running
#define Q9IOMAN_DEV_READY     2

// Every driver's static storage starts with a system part of 46 bytes:
//   +0 port address   +4 last process   +6 busy process   +8 process to wake
//   +10 first open path on the device   +14 reserved
#define Q9IOMAN_DEV_SYSIO_SIZE  46UL
#define Q9IOMAN_DEV_PATHS_OFF   10UL

// One device table entry. On the target the layout is fixed (32 bytes): file managers read
// driver (+0), static storage (+4), descriptor (+8), file manager (+12) and user count (+16)
// through the path descriptor. +18..+31 are free for the manager.
typedef struct {
    Q9IOMAN_Addr driver;            // +0
    Q9IOMAN_Addr statics;           // +4
    Q9IOMAN_Addr descriptor;        // +8
    Q9IOMAN_Addr manager;           // +12
    Q9IOMAN_u16 users;              // +16
    Q9IOMAN_u16 state;              // +18 FREE / PREPARING / READY
    Q9IOMAN_u32 static_size;        // +20 size of the static storage allocation
    Q9IOMAN_u32 reserved0;          // +24
    Q9IOMAN_u32 reserved1;          // +28
} Q9IOMAN_DevEntry;

void q9ioman_68k_devtab_init(Q9IOMAN_DevEntry *table, Q9IOMAN_u16 capacity);
Q9IOMAN_Status q9ioman_68k_attach(Q9IOMAN_DevEntry *table, Q9IOMAN_u16 capacity,
                                  const char *name, Q9IOMAN_u16 mode, Q9IOMAN_Addr frame,
                                  Q9IOMAN_DevEntry **entry, Q9IOMAN_u16 *error);
Q9IOMAN_Status q9ioman_68k_detach(Q9IOMAN_DevEntry *table, Q9IOMAN_u16 capacity,
                                  Q9IOMAN_DevEntry *entry, Q9IOMAN_Addr frame,
                                  Q9IOMAN_u16 *error);

#endif
