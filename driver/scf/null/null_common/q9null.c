//-------------------------------------------------------------------------------------------------
// File:         q9null.c
//
// Description:  shared null SCF driver (module "null"): discards all output and reports EOF on read.
//               Position-independent code without global variables.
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

#include "q9scfdrv.h"

#pragma GCC visibility push(hidden)

uint32_t q9null_init(void *drv_globals, Q9_DevList *dev)
{
    (void)drv_globals;
    (void)dev;
    return 0U;
}

uint32_t q9null_term(void *drv_globals, Q9_DevList *dev)
{
    (void)drv_globals;
    (void)dev;
    return 0U;
}

int32_t q9null_read(void *drv_globals, Q9_DevList *dev)
{
    (void)drv_globals;
    (void)dev;
    return Q9_SCFDRV_EOF;
}

uint32_t q9null_write(void *drv_globals, Q9_DevList *dev, uint8_t ch)
{
    (void)drv_globals;
    (void)dev;
    (void)ch;
    return 0U;
}

int32_t q9null_ready(void *drv_globals, Q9_DevList *dev)
{
    (void)drv_globals;
    (void)dev;
    return Q9_SCFDRV_EOF;
}

#pragma GCC visibility pop
