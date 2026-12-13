// Service-block driver entry: convert EBX to a C argument.
#include "q9x86_svcnum.h"
#include "modmac.inc"
    Q9X_MODHDR 0x0e, 1, 0xa0, 0, 2, 64, 1024
mod_name:
    .asciz "rbram"
    .balign 4
mod_entry:
    pushl %ebx
    call q9_mapped_init
    addl $4, %esp
    ret
mod_end:
