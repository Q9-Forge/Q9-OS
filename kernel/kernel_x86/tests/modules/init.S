//-------------------------------------------------------------------------------------------------
// File:         init.S
//
// Description:  Test configuration module "init" in the Q9 layout: a system module whose execution
//               offset points to the configuration record. Name fields are offsets from the module
//               start.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"
#include "modmac.inc"

    /* Type 0x0C (system), language 0, attributes 0x80. */
    Q9X_MODHDR 0x0C, 0, 0x80, 0, 1, 0, 0

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Configuration record (packed; see q9x86_initmod.c for the fields).
// Parameter:    void                             no parameter
// Return:       not code: the configuration record
//-------------------------------------------------------------------------------------------------
mod_entry:
    .long 0                             /* 0x00 top limit of free RAM */
    .long 0                             /* 0x04 installation site code */
    .long 80386                         /* 0x08 CPU class */
    .long str_install - mod_start       /* 0x0C installation name */
    .long str_revision - mod_start      /* 0x10 revision string */
    .long str_sysgo - mod_start         /* 0x14 first process module */
    .long str_params - mod_start        /* 0x18 its parameter string */
    .long 0                             /* 0x1C system device (none) */
    .long 0                             /* 0x20 console (none) */
    .long 0                             /* 0x24 customization modules */
    .long 0                             /* 0x28 ticker */
    .long 0                             /* 0x2C real time clock */
    .long 0                             /* 0x30 I/O manager */
    .long 0                             /* 0x34 user accounting */
    .long 0                             /* 0x38 memory list */
    .word 48                            /* 0x3C process table entries */
    .word 32                            /* 0x3E path table entries */
    .word 16                            /* 0x40 event table entries */
    .word 100                           /* 0x42 ticks per second */
    .word 2                             /* 0x44 ticks per time slice */
    .word 128                           /* 0x46 initial system priority */
    .word 0                             /* 0x48 minimum priority */
    .word 0                             /* 0x4A maximum natural age */
    .word 256                           /* 0x4C dispatch table entries */
    .word 0                             /* 0x4E system specific flags */
    .word 0                             /* 0x50 time zone */
    .byte 0, 1, 0, 0                    /* 0x52 level/version */
    .byte 0                             /* 0x56 compatibility flags */
    .byte 0                             /* 0x57 reserved */
    .word 32                            /* 0x58 maximum pending signals */
    .long str_preio - mod_start         /* 0x5A pre-I/O module list */
    .long 0                             /* 0x5E cache list */
    .fill 20, 1, 0                      /* 0x62 reserved */

mod_name:
    .asciz "init"
str_install:
    .asciz "Q9-OS x86 test system"
str_revision:
    .asciz "Q9-OS/x86 V0.1"
str_sysgo:
    .asciz "sysgo"
str_params:
    .asciz "q9 test"
str_preio:
    .asciz "q9sysmod nosuchmod"         /* the second one does not exist */

mod_end:
