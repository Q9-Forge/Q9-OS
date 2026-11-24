/*
 * File:        q9trap.S
 * Description: Test trap handler module (type 0x0B, supervisor state)
 *              for Q$Tlink and trap calls. It owns 16 bytes of statics:
 *              the init routine stores 0x1000 there; a trap call returns
 *              that value + the caller's EAX + the function number and
 *              counts the calls in the second word.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-17
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-17  fbl   Initial version.
 */

#include "q9x86_svcnum.h"
#include "modmac.inc"

    /* Supervisor-state attribute (0x20) is required for trap handlers. */
    Q9X_MODHDR 0x0B, 1, 0xA0, 0, 1, 16, 0, 0, trap_init - mod_start

mod_name:
    .asciz "q9trap"

    .balign 4
/*
 * mod_entry
 * Trap call entry, called by the kernel in system state.
 *
 * Parameters:
 *   EAX        - caller's EAX (and its other registers except EBX)
 *   EBX        - statics of this handler
 *   (%esp)     - caller's EBX
 *   4(%esp)    - trap number (low word), function number (high word)
 * Returns:
 *   EAX - result for the caller; the two stack values are removed.
 */
mod_entry:
    popl %edx                           /* caller's EBX, not needed */
    popl %edx                           /* trap and function */
    shrl $16, %edx
    addl %edx, %eax
    addl (%ebx), %eax
    incl 4(%ebx)
    ret

/*
 * trap_init
 * Called once by Q$Tlink.
 *
 * Parameters:
 *   EAX - trap number, EBX - statics; 4(%esp) extra memory size,
 *   8(%esp) statics of the process
 * Returns:
 *   Nothing.
 */
trap_init:
    movl $0x1000, (%ebx)
    movl $0, 4(%ebx)
    ret

mod_end:
