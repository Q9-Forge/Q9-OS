//-------------------------------------------------------------------------------------------------
// File:         q9null_x86.c
//
// Description:  x86 null SCF driver (module "null"): discards all output and reports EOF on read.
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

#include "q9scfdrv_x86.h"

#pragma GCC visibility push(hidden)

uint32_t q9nullx_init(void *drv_globals, Q9_DevList *dev)
{
    (void)drv_globals;
    (void)dev;
    return 0U;
}

uint32_t q9nullx_term(void *drv_globals, Q9_DevList *dev)
{
    (void)drv_globals;
    (void)dev;
    return 0U;
}

int32_t q9nullx_read(void *drv_globals, Q9_DevList *dev)
{
    (void)drv_globals;
    (void)dev;
    return Q9_SCFDRV_EOF;
}

uint32_t q9nullx_write(void *drv_globals, Q9_DevList *dev, uint8_t ch)
{
    (void)drv_globals;
    (void)dev;
    (void)ch;
    return 0U;
}

int32_t q9nullx_ready(void *drv_globals, Q9_DevList *dev)
{
    (void)drv_globals;
    (void)dev;
    return Q9_SCFDRV_EOF;
}

#pragma GCC visibility pop
