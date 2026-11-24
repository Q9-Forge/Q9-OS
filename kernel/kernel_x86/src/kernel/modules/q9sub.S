/*
 * File:        q9sub.S
 * Description: Test module "q9sub": a subroutine library (module type
 *              2) for the Q$Slink check. Its entry stores 0x5A in the
 *              first word of its static data and returns it.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-15
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-15  fbl   Initial version.
 */

#include "q9x86_svcnum.h"
#include "modmac.inc"

    Q9X_MODHDR 2, 1, 0x80, 0, 1, 16, 256

mod_name:
    .asciz "q9sub"

    .balign 4
/*
 * mod_entry
 * Library entry as called by the test.
 *
 * Parameters:
 *   EBX - static data of the library (from Q$Slink)
 * Returns:
 *   EAX - 0x5A (also stored at 0(%ebx))
 */
mod_entry:
    movl $0x5A, %eax
    movl %eax, (%ebx)
    ret

mod_end:
