//-------------------------------------------------------------------------------------------------
// File:         desc_dd.S
//
// Description:  Disk descriptor for the 32-bit service ABI.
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

#include "../../../kernel/core/module_header.inc"

#ifndef Q9_DD_NAME
#error "A physical disk descriptor requires Q9_DD_NAME"
#endif
#ifndef Q9_DD_UNIT
#define Q9_DD_UNIT 0
#endif
#ifndef Q9_DD_MODE
#define Q9_DD_MODE 0x87
#endif
#ifndef Q9_DD_FM
#define Q9_DD_FM "rbf"
#endif
    /* Type 0x0F (Q9_MT_DEVDESC), language 0, attributes 0x80. */
    Q9X_MODHDR 0x0F, 0, 0x80, 0, 1, 0, 0

/* Q9_DevDesc layout (include/q9io_32.h): 24 bytes */
mod_entry:
    .long Q9_DD_PORT                    /* 0x00 port: primary IDE base I/O port */
    .short Q9_DD_UNIT
    .short 192                           /* 0x06 pd_size (>= sizeof(Q9RBFX_PathDesc)) */
    .short 1                             /* 0x08 type: Q9_DT_RBF */
    .short Q9_DD_MODE
    .long str_fm - mod_start            /* 0x0C fm_name */
    .long str_drv - mod_start           /* 0x10 drv_name */
    .short 2                             /* 0x14 dev_class: Q9_DC_RND */
    .short 0                             /* 0x16 reserved */

mod_name:
    .asciz Q9_DD_NAME
str_fm:
    .asciz Q9_DD_FM
str_drv:
    .asciz Q9_DD_DRIVER

mod_end:
