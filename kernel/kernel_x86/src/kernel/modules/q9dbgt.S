//-------------------------------------------------------------------------------------------------
// File:         q9dbgt.S
//
// Description:  Test module "q9dbgt" (user state): the program sysgo runs under debugger control.
//               The offsets of its instructions from the entry are fixed (sysgo relies on them):
//               +0 movl $1, %eax +5 movl $2, %ebx +10 addl %ebx, %eax +12 nop +13 nop +14 jmp +18
//               +16 ud2 +18 Q$Exit with EAX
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
    .asciz "q9dbgt"

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry.
// Parameter:    EAX                              fork parameter record
//               EBX                              static data
// Return:       Never; ends with Q$Exit and the status in EAX (3 when run freely).
//-------------------------------------------------------------------------------------------------
mod_entry:
    .byte 0xB8                          /* +0  movl $1, %eax */
    .long 1
    .byte 0xBB                          /* +5  movl $2, %ebx */
    .long 2
    .byte 0x01, 0xD8                    /* +10 addl %ebx, %eax */
    .byte 0x90                          /* +12 nop (breakpoint) */
    .byte 0x90                          /* +13 nop */
    .byte 0xEB, 0x02                    /* +14 jmp +18 */
    .byte 0x0F, 0x0B                    /* +16 ud2 (exception) */
    Q9X_EXIT %eax                       /* +18 */

mod_end:
