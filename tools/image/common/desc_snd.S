#include "../../../kernel/kernel_common/module_header.inc"
    Q9X_MODHDR 0x0F, 0, 0x80, 0, 1, 0, 0
mod_entry:
    .long 0
    .short 0, 256, 17, 2    /* Q9_DT_MFM, write only */
    .long str_fm - mod_start, str_drv - mod_start
    .short 1, 0
mod_name: .asciz "snd"
str_fm: .asciz "sndfm"
str_drv: .asciz Q9_SOUND_DRIVER
mod_end:
