//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_target.c
//
// Description:  Link between the 68k module entry (q9ioman_68k_entry.a) and the C dispatcher:
//               uses the resident manager and the name mapping of the module entry.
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

#include "q9ioman_68k.h"
#include "q9ioman_system.h"

// Implemented in q9ioman_68k_entry.a.
Q9IOMAN_Status q9ioman_68k_resolve_path(void *context, Q9IOMAN_u32 address, const char **path,
                                        Q9IOMAN_u32 *bytes_including_nul);

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_call
// Description:  Called by the service entries of the module for one I/O service.
// Parameter:    Q9IOMAN_u16 callcode             service number (Q9_IO_*)
//               unsigned char *frame             register frame of the caller (A5)
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failing manager status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_call(Q9IOMAN_u16 callcode, unsigned char *frame)
{
    Q9IOMAN_Manager *manager = q9ioman_system_manager();

    return q9ioman_68k_dispatch(callcode, manager, frame, q9ioman_68k_resolve_path, 0);
}
