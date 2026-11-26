//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_procio.h
//
// Description:  Process services of the 68k I/O manager: relative names, Q$ChgDir, Q$MakDir,
//               Q$Delete, Q$Load and the start of the system process (q9ioman_68k_procio.c).
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9IOMAN_68K_PROCIO_H
#define Q9IOMAN_68K_PROCIO_H

#include "q9ioman_68k_pathdesc.h"

#define Q9_SVC_LOAD    0x01U    // Q$Load
#define Q9_IO_DUP      0x82U    // Q$Dup
#define Q9_ERR_EOF     0xD3U    // end of file
#define Q9_ERR_BPNAM   0xD7U    // bad path name
#define Q9_ERR_PNNF    0xD8U    // path name not found

Q9IOMAN_Status q9ioman_68k_name_open(Q9IOMAN_DevPathTable *table, const char *name,
                                     Q9IOMAN_u16 mode, int create, Q9IOMAN_Addr frame,
                                     const Q9IOMAN_Caller *caller, Q9IOMAN_u16 *path,
                                     Q9IOMAN_u16 *error);
Q9IOMAN_Status q9ioman_68k_name_service(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 fm_index,
                                        Q9IOMAN_Addr frame, const Q9IOMAN_Caller *caller,
                                        Q9IOMAN_u16 *error);
Q9IOMAN_Status q9ioman_68k_chgdir(Q9IOMAN_DevPathTable *table, Q9IOMAN_Addr frame,
                                  const Q9IOMAN_Caller *caller, Q9IOMAN_u16 *error);
Q9IOMAN_Status q9ioman_68k_load(Q9IOMAN_DevPathTable *table, Q9IOMAN_Addr frame,
                                const Q9IOMAN_Caller *caller, Q9IOMAN_u16 *error);
void q9ioman_68k_start_system(Q9IOMAN_DevPathTable *table);

#endif
