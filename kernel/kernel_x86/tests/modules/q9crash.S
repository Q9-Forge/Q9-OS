//-------------------------------------------------------------------------------------------------
// File:         q9crash.S
//
// Description:  Test module "q9crash": executes an invalid opcode so the kernel has to terminate
//               the process (trap 6).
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

#include "q9x86_svcnum.h"
#include "modmac.inc"

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9crash"
msg_crash:
    .ascii "q9crash: executing ud2\n"
    .equ MSG_CRASH_LEN, . - msg_crash

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry: announce, then raise an invalid-opcode exception.
// Parameter:    EAX                              process parameter
//               EBX                              static data base
// Return:       Never (the kernel kills the process).
//-------------------------------------------------------------------------------------------------
mod_entry:
    call base
base:
    popl %esi
    Q9X_PRINT msg_crash, MSG_CRASH_LEN
    ud2

mod_end:
