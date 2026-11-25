//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_bind.h
//
// Description:  Binds a device name to its descriptor, file manager and driver modules: each
//               is linked through the kernel and checked. A failure gives every link back.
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

#ifndef Q9IOMAN_68K_BIND_H
#define Q9IOMAN_68K_BIND_H

#include "q9ioman_68k_module.h"
#include "q9ioman_68k_kernel.h"

// The three linked modules of a device; 0 = not linked.
// The decoded descriptor and entry tables are separate caller objects: the C front end of
// the Q9 toolchain cannot take the address of a member through a pointer or index an array
// inside a nested struct, so this struct stays flat.
typedef struct {
    Q9IOMAN_Addr descriptor;
    Q9IOMAN_Addr manager;
    Q9IOMAN_Addr driver;
} Q9IOMAN_DeviceBinding;

Q9IOMAN_Status q9ioman_68k_bind(const char *name, Q9IOMAN_DeviceBinding *binding,
                                Q9IOMAN_DeviceDesc *desc, Q9IOMAN_ManagerEntries *manager,
                                Q9IOMAN_DriverEntries *driver, Q9IOMAN_u16 *error);
void q9ioman_68k_unbind(Q9IOMAN_DeviceBinding *binding);

#endif
