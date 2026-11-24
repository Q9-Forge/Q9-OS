//-------------------------------------------------------------------------------------------------
// File:         q9super.S
//
// Description:  Test module "q9super": carries the supervisor-state attribute and therefore runs
//               in ring 0. Checks its privilege level and executes a privileged instruction.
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

    /* Attributes 0xA0 = re-entrant + supervisor state. */
    Q9X_MODHDR 1, 1, 0xA0, 0, 1, 0, 4096

mod_name:
    .asciz "q9super"
msg_super:
    .ascii "q9super: ring 0 ok\n"
    .equ MSG_SUPER_LEN, . - msg_super

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry (system state).
// Parameter:    EAX                              process parameter
//               EBX                              static data base
// Return:       EAX - exit status: 0, or 9 when not running in ring 0
//-------------------------------------------------------------------------------------------------
mod_entry:
    call base
base:
    popl %esi
    movw %cs, %ax                       /* privilege level = CS bits 0-1 */
    testl $3, %eax
    jnz wrong_ring
    pushfl                              /* privileged: allowed in ring 0 */
    cli
    popfl
    Q9X_PRINT msg_super, MSG_SUPER_LEN
    Q9X_EXIT $0

wrong_ring:
    Q9X_EXIT $9

mod_end:
