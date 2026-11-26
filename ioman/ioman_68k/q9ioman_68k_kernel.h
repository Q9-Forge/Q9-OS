//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_kernel.h
//
// Description:  Kernel services used by the 68k I/O manager. On the target they are short
//               assembler routines in q9ioman_68k_entry.a; host tests provide their own
//               versions. All return 0 or the Q9 error number of the failed service.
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
// 26-11-26| 0.11| Q$VModul and Q$Link with all results                                     | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9IOMAN_68K_KERNEL_H
#define Q9IOMAN_68K_KERNEL_H

#include "q9ioman.h"

// Memory address: 32 bits on the target, pointer width on a 64-bit test host.
typedef unsigned long Q9IOMAN_Addr;

// Module type filters for q9ioman_68k_link (type in the high byte, any language).
#define Q9IOMAN_LINK_DESCRIPTOR  0x0f00UL
#define Q9IOMAN_LINK_FILEMANAGER 0x0d00UL
#define Q9IOMAN_LINK_DRIVER      0x0e00UL

// Q$Link: finds a module by name and type and counts the link; *module = module address.
Q9IOMAN_u32 q9ioman_68k_link(const char *name, Q9IOMAN_u32 tylang, Q9IOMAN_Addr *module);
// Q$UnLink: gives one link back.
Q9IOMAN_u32 q9ioman_68k_unlink(Q9IOMAN_Addr module);
// Q$SRqMem: system memory; *granted = size actually allocated.
Q9IOMAN_u32 q9ioman_68k_alloc(Q9IOMAN_u32 size, Q9IOMAN_Addr *address, Q9IOMAN_u32 *granted);
// Q$SRtMem: returns system memory.
Q9IOMAN_u32 q9ioman_68k_free(Q9IOMAN_u32 size, Q9IOMAN_Addr address);
// Calls a driver entry: A1 = descriptor, A2 = static storage, A4 = current process,
// A5 = register frame (may be 0), A6 = 0; result carry and D1.w.
Q9IOMAN_u32 q9ioman_68k_driver_call(Q9IOMAN_Addr entry, Q9IOMAN_Addr descriptor,
                                    Q9IOMAN_Addr statics, Q9IOMAN_Addr frame);
// Calls a file manager entry: A1 = path descriptor, A4 = current process, A5 = register
// frame, A6 = 0; result carry and D1.w, other results in the frame.
// callcode is the service run (stored in the frame for the file manager while it runs).
Q9IOMAN_u32 q9ioman_68k_fm_call(Q9IOMAN_Addr entry, Q9IOMAN_Addr path_desc,
                                Q9IOMAN_Addr frame, Q9IOMAN_u32 callcode);

// Results of q9ioman_68k_link_info (offsets used by q9ioman_68k_kernel.a).
typedef struct {
    Q9IOMAN_u32 tylang;             // +0 type/language
    Q9IOMAN_u32 attrev;             // +4 attributes/revision
    Q9IOMAN_Addr entry;             // +8 execution entry
    Q9IOMAN_Addr module;            // +12 module
} Q9IOMAN_LinkInfo;

Q9IOMAN_u32 q9ioman_68k_vmodul(Q9IOMAN_Addr module, Q9IOMAN_u32 size);
Q9IOMAN_u32 q9ioman_68k_link_info(const char *name, Q9IOMAN_LinkInfo *info);
Q9IOMAN_u32 q9ioman_68k_sleep(Q9IOMAN_u32 ticks);
Q9IOMAN_u32 q9ioman_68k_send(Q9IOMAN_u32 pid, Q9IOMAN_u32 signal);
// Q$GProcP: 0 if the process exists, else the error number.
Q9IOMAN_u32 q9ioman_68k_gprocp(Q9IOMAN_u32 pid);

#endif
