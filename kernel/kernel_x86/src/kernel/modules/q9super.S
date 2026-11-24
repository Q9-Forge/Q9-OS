/*
 * File:        q9super.S
 * Description: Test module "q9super": carries the supervisor-state
 *              attribute and therefore runs in ring 0. Checks its
 *              privilege level and executes a privileged instruction.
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

    /* Attributes 0xA0 = re-entrant + supervisor state. */
    Q9X_MODHDR 1, 1, 0xA0, 0, 1, 0, 4096

mod_name:
    .asciz "q9super"
msg_super:
    .ascii "q9super: ring 0 ok\n"
    .equ MSG_SUPER_LEN, . - msg_super

    .balign 4
/*
 * mod_entry
 * Process entry (system state).
 *
 * Parameters:
 *   EAX - process parameter, EBX - static data base
 * Returns:
 *   EAX - exit status: 0, or 9 when not running in ring 0
 */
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
