/*
 * File:        q9dbgt.S
 * Description: Test module "q9dbgt" (user state): the program sysgo runs
 *              under debugger control. The offsets of its instructions
 *              from the entry are fixed (sysgo relies on them):
 *                +0  movl $1, %eax      +5  movl $2, %ebx
 *                +10 addl %ebx, %eax    +12 nop   +13 nop
 *                +14 jmp +18            +16 ud2   +18 Q$Exit with EAX
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-24
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-24  fbl   Initial version.
 */

#include "q9x86_svcnum.h"
#include "modmac.inc"

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9dbgt"

    .balign 4
/*
 * mod_entry
 * Process entry.
 *
 * Parameters:
 *   EAX - fork parameter record, EBX - static data
 * Returns:
 *   Never; ends with Q$Exit and the status in EAX (3 when run freely).
 */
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
