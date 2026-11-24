/*
 * File:        q9priv.S
 * Description: Test module "q9priv" (user state): executes a privileged
 *              instruction, so the kernel has to terminate the process
 *              with a general protection fault (trap 13).
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 *   2    2026-11-15  fbl   Ends with Q$Exit instead of RET.
 */

#include "q9x86_svcnum.h"
#include "modmac.inc"

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9priv"
msg_priv:
    .ascii "q9priv: executing cli\n"
    .equ MSG_PRIV_LEN, . - msg_priv

    .balign 4
/*
 * mod_entry
 * Process entry: announce, then try to disable interrupts from ring 3.
 *
 * Parameters:
 *   EAX - process parameter, EBX - static data base
 * Returns:
 *   EAX - 9 if the instruction was not trapped (must not happen)
 */
mod_entry:
    call base
base:
    popl %esi
    Q9X_PRINT msg_priv, MSG_PRIV_LEN
    cli                                 /* #GP in ring 3 (IOPL 0) */
    Q9X_EXIT $9

mod_end:
