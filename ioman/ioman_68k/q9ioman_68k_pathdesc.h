//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_pathdesc.h
//
// Description:  Paths served by a 68k file manager module. Each such path owns a 256-byte path
//               descriptor that the file manager and the driver read and write; the I/O
//               manager fills its common part, chains it into the device's path list and
//               forwards the path services to the file manager entries.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-26| 0.11| Name entries on an attached device, Q$Dup, close with several users      | cla
// 26-11-26| 0.12| Q$GetStt SS_OPT and SS_DEVNM answered by the I/O manager                 | cla
// 26-11-27| 0.13| Q$SGetSt on a system path number                                         | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9IOMAN_68K_PATHDESC_H
#define Q9IOMAN_68K_PATHDESC_H

#include "q9ioman_68k_devtab.h"

// System path numbers of these paths: 33 .. 62. Numbers 1 .. 32 belong to the CPU-neutral
// manager. (No U suffix: the Q9 C front end rejects it in array sizes.)
#define Q9IOMAN_DEVPATH_FIRST 33
#define Q9IOMAN_DEVPATH_COUNT 30

// Path descriptor layout (big endian).
#define Q9IOMAN_PD_SIZE    256UL
#define Q9IOMAN_PD_NUMBER  0x00UL   // word: system path number
#define Q9IOMAN_PD_MODE    0x02UL   // byte: access mode
#define Q9IOMAN_PD_DEVICE  0x04UL   // long: device table entry
#define Q9IOMAN_PD_CPROC   0x08UL   // word: current process id
#define Q9IOMAN_PD_FRAME   0x0aUL   // long: caller's register frame
#define Q9IOMAN_PD_BUFFER  0x0eUL   // long: buffer (file manager)
#define Q9IOMAN_PD_USER    0x12UL   // long: group/user of the opener
#define Q9IOMAN_PD_NEXT    0x16UL   // long: next path on the same device
#define Q9IOMAN_PD_COUNT   0x1aUL   // word: number of users of this path
#define Q9IOMAN_PD_LPROC   0x1cUL   // word: last process
#define Q9IOMAN_PD_OPTIONS 0x80UL   // device options copied from the descriptor
#define Q9IOMAN_PD_OPTION_MAX 128UL // room for options (Q9IOMAN_PD_SIZE - Q9IOMAN_PD_OPTIONS)

// Q$GetStt codes the I/O manager answers itself, and what it needs for them
#define Q9IOMAN_IO_GETSTT  0x8DU    // Q$GetStt

// Access mode a transfer needs in PD_MODE (reference manager: Read/ReadLn mask 5, Write/WritLn 2)
#define Q9IOMAN_IO_READ    0x89U    // Q$Read
#define Q9IOMAN_IO_WRITE   0x8AU    // Q$Write
#define Q9IOMAN_IO_READLN  0x8BU    // Q$ReadLn
#define Q9IOMAN_IO_WRITLN  0x8CU    // Q$WritLn
#define Q9IOMAN_MODE_READ  0x05U    // read or execute
#define Q9IOMAN_MODE_WRITE 0x02U    // write
#define Q9IOMAN_SS_OPT     0UL      // option section of the path descriptor
#define Q9IOMAN_SS_DEVNM   14UL     // device name
#define Q9IOMAN_DEVNM_MAX  32UL     // longest device name with its zero byte
#define Q9IOMAN_MOD_NAME   0x0cUL   // module header: offset of the name offset
#define Q9IOMAN_FRAME_D1   0x04UL   // register frame: D1 (status code in the low word)
#define Q9IOMAN_FRAME_A0   0x20UL   // register frame: A0 (caller's buffer)

// File manager table index = service number - $83.
#define Q9IOMAN_FM_CREATE 0U
#define Q9IOMAN_FM_OPEN   1U
#define Q9IOMAN_FM_MAKDIR 2U
#define Q9IOMAN_FM_CHGDIR 3U
#define Q9IOMAN_FM_DELETE 4U
#define Q9IOMAN_FM_CLOSE  12U

// One slot; pd = 0 while no descriptor is allocated.
typedef struct {
    Q9IOMAN_Addr pd;
    Q9IOMAN_DevEntry *device;
    Q9IOMAN_u16 state;              // Q9IOMAN_DEV_FREE / PREPARING / READY
} Q9IOMAN_DevPath;

// Slots and device table the path functions work on.
typedef struct {
    Q9IOMAN_DevPath *slots;
    Q9IOMAN_u16 slot_count;
    Q9IOMAN_DevEntry *devices;
    Q9IOMAN_u16 device_count;
} Q9IOMAN_DevPathTable;

// Process that issued the service.
typedef struct {
    Q9IOMAN_u16 id;
    Q9IOMAN_u32 user;
} Q9IOMAN_Caller;

int q9ioman_68k_is_devpath(Q9IOMAN_u16 path);
void q9ioman_68k_devpath_init(Q9IOMAN_DevPathTable *table);
Q9IOMAN_Status q9ioman_68k_devpath_open(Q9IOMAN_DevPathTable *table, const char *device,
                                        Q9IOMAN_u16 mode, int create, Q9IOMAN_Addr frame,
                                        const Q9IOMAN_Caller *caller, Q9IOMAN_u16 *path,
                                        Q9IOMAN_u16 *error);
Q9IOMAN_Status q9ioman_68k_devpath_call(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 path,
                                        Q9IOMAN_u16 callcode, Q9IOMAN_Addr frame,
                                        const Q9IOMAN_Caller *caller, Q9IOMAN_u16 *error);
Q9IOMAN_Status q9ioman_68k_devpath_sgetst(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 path,
                                          Q9IOMAN_Addr frame, const Q9IOMAN_Caller *caller,
                                          Q9IOMAN_u16 *error);
Q9IOMAN_Status q9ioman_68k_devpath_close(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 path,
                                         Q9IOMAN_Addr frame, const Q9IOMAN_Caller *caller,
                                         Q9IOMAN_u16 *error);
Q9IOMAN_Status q9ioman_68k_devpath_run(Q9IOMAN_DevPathTable *table, Q9IOMAN_DevEntry *dev,
                                       Q9IOMAN_u16 mode, Q9IOMAN_u16 fm_index,
                                       Q9IOMAN_Addr frame, const Q9IOMAN_Caller *caller,
                                       Q9IOMAN_u16 *path, Q9IOMAN_u16 *error);
Q9IOMAN_Status q9ioman_68k_devpath_dup(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 path,
                                       Q9IOMAN_u16 *error);

// Implemented in q9ioman_68k_svc.c: waits once for a process that is inside a file manager call
// on a path. Returns 0 to look at the path again, else the Q9 error number (a deadly signal,
// as the reference manager reports it); *gone = 1 if the owner no longer exists.
Q9IOMAN_u16 q9ioman_68k_wait_owner(Q9IOMAN_u16 owner, Q9IOMAN_u16 self, int *gone);

#endif
