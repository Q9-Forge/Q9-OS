#include "../../../kernel/core/module_header.inc"
    Q9X_MODHDR 0x0F, 0, 0x80, 0, 1, 0, 0
mod_entry:
    .long 0
    .short 0,192,7,3  /* unit, path size, Q9_DT_SOCK, read/write */
    .long str_fm - mod_start
    .long 0           /* driverless service */
    .short 1,0
mod_name:
    .asciz "sock"
str_fm:
    .asciz "sockman"
mod_end:
