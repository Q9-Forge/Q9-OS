#define FM_NAME "sndfm"
#define FM_DISPATCH sound_dispatch
#include "fm_pic.inc"
#include "q9k_osglob.h"
.globl pc_kcall
.hidden pc_kcall
pc_kcall:
    pushl %ebx
    movl 8(%esp), %eax
    movl %fs:0, %ebx
    call *Q9X_OG_SYSCALL(%ebx)
    popl %ebx
    ret
.globl sound_tick
.hidden sound_tick
sound_tick:
    call sound_poll
    movl $0xb0, %eax
    ret
mod_end:
