/*
 * File:        q9crash.S
 * Description: Test module "q9crash": executes an invalid opcode so the
 *              kernel has to terminate the process (trap 6).
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 *   2    2026-11-15  fbl   Uses Q9X_PRINT (Q9 parameter block).
 */

#include "q9x86_svcnum.h"
#include "modmac.inc"

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9crash"
msg_crash:
    .ascii "q9crash: executing ud2\n"
    .equ MSG_CRASH_LEN, . - msg_crash

    .balign 4
/*
 * mod_entry
 * Process entry: announce, then raise an invalid-opcode exception.
 *
 * Parameters:
 *   EAX - process parameter, EBX - static data base
 * Returns:
 *   Never (the kernel kills the process).
 */
mod_entry:
    call base
base:
    popl %esi
    Q9X_PRINT msg_crash, MSG_CRASH_LEN
    ud2

mod_end:
