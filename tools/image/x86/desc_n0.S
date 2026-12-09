//-------------------------------------------------------------------------------------------------
// File:         desc_n0.S
//
// Description:  Pure Q9 x86 device descriptor module "null": null device bound to file manager
//               "scf" and driver "nuldrv".
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"
#include "modmac.inc"

    /* Type 0x0F (Q9_MT_DEVDESC), language 0, attributes 0x80. */
    Q9X_MODHDR 0x0F, 0, 0x80, 0, 1, 0, 0

/* Q9_DevDesc layout (include/q9io_x86.h): 24 bytes */
mod_entry:
    .long 0                             /* 0x00 port */
    .short 0                             /* 0x04 unit */
    .short 256                           /* 0x06 pd_size (>= sizeof(Q9SCFX_PathDesc)) */
    .short 0                             /* 0x08 type: Q9_DT_SCF */
    .short 3                             /* 0x0A mode: read + write */
    .long str_fm - mod_start            /* 0x0C fm_name */
    .long str_drv - mod_start           /* 0x10 drv_name */
    .short 1                             /* 0x14 dev_class: Q9_DC_SEQ */
    .short 0                             /* 0x16 reserved */

mod_name:
    .asciz "null"
str_fm:
    .asciz "scf"
str_drv:
    .asciz "nuldrv"

mod_end:
