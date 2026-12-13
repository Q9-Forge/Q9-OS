//-------------------------------------------------------------------------------------------------
// File:         desc_dd.S
//
// Description:  Pure Q9 x86 device descriptor module "dd": primary IDE/ATA PIO disk (0x1F0,
//               drive 0) bound to file manager "rbf" and driver "rbata".
// Owner:        gud / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 2)                           | gud
// 26-12-13| 0.11| File manager rbf32 (32-bit RBF; also used by the ESP32 build)            | cla
// 26-12-13| 0.12| File manager rbf (module of the file rbf32 on x86 and ESP32)             | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"
#include "modmac.inc"
#ifndef Q9_DD_PORT
#define Q9_DD_PORT 0x1f0
#define Q9_DD_DRIVER "rbata"
#endif

    /* Type 0x0F (Q9_MT_DEVDESC), language 0, attributes 0x80. */
    Q9X_MODHDR 0x0F, 0, 0x80, 0, 1, 0, 0

/* Q9_DevDesc layout (include/q9io_x86.h): 24 bytes */
mod_entry:
    .long Q9_DD_PORT                    /* 0x00 port: primary IDE base I/O port */
    .short 0                             /* 0x04 unit: master drive (0) */
    .short 192                           /* 0x06 pd_size (>= sizeof(Q9RBFX_PathDesc)) */
    .short 1                             /* 0x08 type: Q9_DT_RBF */
    .short 0x87                          /* 0x0A mode: read + write + exec + dir */
    .long str_fm - mod_start            /* 0x0C fm_name */
    .long str_drv - mod_start           /* 0x10 drv_name */
    .short 2                             /* 0x14 dev_class: Q9_DC_RND */
    .short 0                             /* 0x16 reserved */

mod_name:
    .asciz "dd"
str_fm:
    .asciz "rbf"
str_drv:
    .asciz Q9_DD_DRIVER

mod_end:
