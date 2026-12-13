//-------------------------------------------------------------------------------------------------
// File:         q9sub.S
//
// Description:  Test module "q9sub": a subroutine library (module type 2) for the Q$Slink check.
//               Its entry stores 0x5A in the first word of its static data and returns it.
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

    Q9X_MODHDR 2, 1, 0x80, 0, 1, 16, 256

mod_name:
    .asciz "q9sub"

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Library entry as called by the test.
// Parameter:    EBX                              static data of the library (from Q$Slink)
// Return:       EAX - 0x5A (also stored at 0(%ebx))
//-------------------------------------------------------------------------------------------------
mod_entry:
    movl $0x5A, %eax
    movl %eax, (%ebx)
    ret

mod_end:
