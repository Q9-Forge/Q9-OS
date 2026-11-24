//-------------------------------------------------------------------------------------------------
// File:         q9priv.S
//
// Description:  Test module "q9priv" (user state): executes a privileged instruction, so the
//               kernel has to terminate the process with a general protection fault (trap 13).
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
    .asciz "q9priv"
msg_priv:
    .ascii "q9priv: executing cli\n"
    .equ MSG_PRIV_LEN, . - msg_priv

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry: announce, then try to disable interrupts from ring 3.
// Parameter:    EAX                              process parameter
//               EBX                              static data base
// Return:       EAX - 9 if the instruction was not trapped (must not happen)
//-------------------------------------------------------------------------------------------------
mod_entry:
    call base
base:
    popl %esi
    Q9X_PRINT msg_priv, MSG_PRIV_LEN
    cli                                 /* #GP in ring 3 (IOPL 0) */
    Q9X_EXIT $9

mod_end:
