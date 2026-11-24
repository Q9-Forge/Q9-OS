/*
 * File:        q9child.S
 * Description: Test module "q9child" (user state): checks that it runs
 *              in ring 3, prints three ticks with a short sleep in
 *              between, then returns (exit through the stub).
 * Owner:       afoe
 * Version:     0.2.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 *   2    2026-11-14  fbl   Ring 3 check, Q9X_PRINT.
 *   3    2026-11-14  fbl   Leaves a Q$SRqMem block behind on purpose.
 *   4    2026-11-15  fbl   Q9 parameter blocks.
 *   5    2026-11-15  fbl   Ends with Q$Exit instead of RET.
 */

#include "q9x86_svcnum.h"
#include "modmac.inc"

    Q9X_MODHDR 1, 1, 0x80, 0, 2, 0, 4096

mod_name:
    .asciz "q9child"
msg_tick:
    .ascii "q9child: tick\n"
    .equ MSG_TICK_LEN, . - msg_tick

    .balign 4
/*
 * mod_entry
 * Process entry (position independent, ESI = run address of "base").
 *
 * Parameters:
 *   EAX - process parameter, EBX - static data base
 * Returns:
 *   EAX - exit status: 0, or 9 when not running in ring 3
 */
mod_entry:
    call base
base:
    popl %esi
    movw %cs, %ax                       /* privilege level = CS bits 0-1 */
    andl $3, %eax
    cmpl $3, %eax
    jne wrong_ring

    /* Request system memory and never return it: the kernel has to
     * release it at exit (checked by the boot test's leak check). */
    Q9X_SVC Q9_SVC_SRQMEM, $0, $200, $0, $0
    testl %eax, %eax
    jnz wrong_ring

    movl $3, %edi                       /* loop counter */
loop:
    Q9X_PRINT msg_tick, MSG_TICK_LEN
    Q9X_SVC Q9_SVC_SLEEP, $5, $0, $0, $0
    decl %edi
    jnz loop
    Q9X_EXIT $0

wrong_ring:
    Q9X_EXIT $9

mod_end:
