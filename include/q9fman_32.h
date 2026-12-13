//-------------------------------------------------------------------------------------------------
// File:         q9fman_32.h
//
// Description:  Interface between the Q9 I/O manager and the file managers on the 32-bit parameter-block ABI: the
//               dispatch table of a file manager and the order of its entries. The I/O manager
//               finds the table in the static storage of the file manager, at the offset given
//               by the share field of the module header. Every entry gets two parameters: the
//               parameter block of the caller and the path descriptor (Q9_PathCom), for Attach
//               and Detach the device table entry (Q9_DevList) instead.
//               Calling convention: parameter block in EAX, the second parameter on the stack,
//               result (error number) in EAX, EBX = global static data of the file manager
//               (Q9_DevList.fm_globals). Preserved registers are not defined: the caller saves
//               everything except EAX. The entries are absolute addresses; since they do not
//               follow the C calling convention of the host compiler, they are declared as plain
//               addresses and called through an assembler glue routine.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version                                                          | cla
// 26-11-25| 0.11| Calling convention of the entries documented                             | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9FMAN_32_H
#define Q9FMAN_32_H

#include <stdint.h>

// Index of each file manager function in the dispatch table. The order is part of the Q9
// interface.
#define Q9_FM_ATTACH     0U     // Q$Attach: count users, initialize the device on first use
#define Q9_FM_CHGDIR     1U     // Q$ChgDir: find the new default directory
#define Q9_FM_CLOSE      2U     // Q$Close: finish output, release buffers
#define Q9_FM_CREATE     3U     // Q$Create: create (multi-file devices) and open
#define Q9_FM_DELETE     4U     // Q$Delete: remove a file
#define Q9_FM_DETACH     5U     // Q$Detach: count down users, end the device on last use
#define Q9_FM_DUP        6U     // Q$Dup: the I/O manager does the work, usually nothing to do
#define Q9_FM_GETSTAT    7U     // Q$GetStt: status; unknown codes go to the driver
#define Q9_FM_MAKDIR     8U     // Q$MakDir: create a directory
#define Q9_FM_OPEN       9U     // Q$Open: open a file or device
#define Q9_FM_READ       10U    // Q$Read: binary read
#define Q9_FM_READLN     11U    // Q$ReadLn: read a line with editing
#define Q9_FM_SEEK       12U    // Q$Seek: set the file position
#define Q9_FM_SETSTAT    13U    // Q$SetStt: set status; unknown codes go to the driver
#define Q9_FM_WRITE      14U    // Q$Write: binary write
#define Q9_FM_WRITLN     15U    // Q$WritLn: write a line with editing
#define Q9_FM_COUNT      16U    // number of functions of a complete table

// Dispatch table in the static storage of a file manager. count tells how many entries
// follow; a file manager may provide fewer than Q9_FM_COUNT.
typedef struct {
    uint32_t count;                     // number of entries
    void *entry[Q9_FM_COUNT];           // address of each function (Q9_FM_* order)
} Q9_FmDispatch;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L && UINTPTR_MAX == UINT32_MAX
#include <stddef.h>
_Static_assert(offsetof(Q9_FmDispatch, entry) == 4, "dispatch entries at 4");
_Static_assert(sizeof(Q9_FmDispatch) == 4 + 4 * Q9_FM_COUNT, "dispatch table size");
#endif

#endif
