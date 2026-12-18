//-------------------------------------------------------------------------------------------------
// File:         init.S
//
// Description:  Q9 system configuration for the 32-bit service ABI.
// Owner:        gud / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
// 26-12-07| 0.11| Set system device to /dd (step 2)                                        | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "../../../kernel/core/module_header.inc"

#ifndef Q9_INIT_RTC
#define Q9_INIT_RTC ""
#endif

#ifndef Q9_INIT_PROGRAM
#define Q9_INIT_PROGRAM "sysgo"
#endif
#ifndef Q9_INIT_PATHS
#define Q9_INIT_PATHS 32
#endif
#ifndef Q9_INIT_SYSTEM_DEVICE
#define Q9_INIT_SYSTEM_DEVICE "/dd"
#endif
#ifndef Q9_INIT_CONSOLE
#define Q9_INIT_CONSOLE "/term"
#endif
#ifndef Q9_INIT_IOMAN
#define Q9_INIT_IOMAN "ioman"
#endif

#ifndef Q9X_SYSGO_PARAMS
#define Q9X_SYSGO_PARAMS ""
#endif

    /* Type 0x0C (system), language 0, attributes 0x80. */
    Q9X_MODHDR 0x0C, 0, 0x80, 0, 1, 0, 0

mod_entry:
    .long 0                             /* 0x00 top limit of free RAM */
    .long 0                             /* 0x04 installation site code */
    .long Q9_INIT_CPU                         /* 0x08 CPU class */
    .long str_install - mod_start       /* 0x0C installation name */
    .long str_revision - mod_start      /* 0x10 revision string */
    .long str_sysgo - mod_start         /* 0x14 first process module */
    .long str_params - mod_start        /* 0x18 its parameter string */
    .long str_sysdev - mod_start        /* 0x1C system device */
    .long str_console - mod_start       /* 0x20 console */
    .long 0                             /* 0x24 customization modules */
    .long 0                             /* 0x28 ticker */
    .long str_clock - mod_start         /* 0x2C real time clock */
    .long str_ioman - mod_start         /* 0x30 I/O manager */
    .long 0                             /* 0x34 user accounting */
    .long 0                             /* 0x38 memory list */
    .short Q9_INIT_PROCS                            /* 0x3C process table entries */
    .short Q9_INIT_PATHS                 /* 0x3E path table entries */
    .short 16                            /* 0x40 event table entries */
    .short 100                           /* 0x42 ticks per second */
    .short 2                             /* 0x44 ticks per time slice */
    .short 128                           /* 0x46 initial system priority */
    .short 0                             /* 0x48 minimum priority */
    .short 0                             /* 0x4A maximum natural age */
    .short 256                           /* 0x4C dispatch table entries */
    .short 0                             /* 0x4E system specific flags */
    .short 0                             /* 0x50 time zone */
    .byte 0, 1, 0, 0                    /* 0x52 level/version */
    .byte 0                             /* 0x56 compatibility flags */
    .byte 0                             /* 0x57 reserved */
    .short 32                            /* 0x58 maximum pending signals */
    .long 0                             /* 0x5A pre-I/O module list */
    .long 0                             /* 0x5E cache list */
    .fill 20, 1, 0                      /* 0x62 reserved */

mod_name:
    .asciz "init"
str_install:
    .asciz Q9_INIT_NAME
str_revision:
    .asciz Q9_INIT_REV
str_sysgo:
    .asciz Q9_INIT_PROGRAM
str_params:
    .asciz Q9X_SYSGO_PARAMS
str_sysdev:
    .asciz Q9_INIT_SYSTEM_DEVICE
str_console:
    .asciz Q9_INIT_CONSOLE
str_clock:
    .asciz Q9_INIT_RTC
str_ioman:
    .asciz Q9_INIT_IOMAN

mod_end:
