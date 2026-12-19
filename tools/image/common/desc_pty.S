#include "../../../kernel/core/module_header.inc"
/* IOMan allocates one logical unit shared by both descriptors. */
    Q9X_MODHDR 0x0F,0,0x80,0,1,8224,0
mod_entry:
    .long 0
    .short Q9_PTY_UNIT,704
#ifdef Q9_PTY_MASTER
    .short 8,3
#else
    .short 0,3
#endif
    .long str_fm - mod_start, str_drv - mod_start
    .short 1,0
#ifndef Q9_PTY_MASTER
#include "scf_options.inc"
#endif
mod_name:
    .asciz Q9_PTY_NAME
str_fm:
#ifdef Q9_PTY_MASTER
    .asciz "pkman"
#else
    .asciz "scf"
#endif
str_drv:
    .asciz "pkdvr"
mod_end:
