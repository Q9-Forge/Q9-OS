//-------------------------------------------------------------------------------------------------
// File:         q9rbfdrv_x86.h
//
// Description:  Interface between the Q9 x86 RBF file manager and Q9 x86 block device drivers
//               (e.g. ata). When a block driver is first attached, RBF calls the driver's module
//               entry (exec) with EBX = drv_globals; the driver fills this dispatch table at
//               offset 0 of drv_static with position-independent runtime function pointers.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 2)                           | gud
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9RBFDRV_X86_H
#define Q9RBFDRV_X86_H

#include <stdint.h>
#include "q9io_x86.h"

#define Q9_RBFDRV_MAGIC     0x51395244U     // "Q9RD"
#define Q9_RBF_SECTOR_SIZE  512U            // physical ATA/IDE sector size in bytes

// Block driver dispatch table placed at offset 0 of drv_static.
typedef struct {
    uint32_t magic;                                                         // Q9_RBFDRV_MAGIC
    uint32_t (*init)(void *drv_globals, Q9_DevList *dev);                   // first attach
    uint32_t (*term)(void *drv_globals, Q9_DevList *dev);                   // last detach
    uint32_t (*read_sec)(void *drv_globals, Q9_DevList *dev,
                         uint32_t lba, uint8_t *buf);                       // read 1 512-B sector
    uint32_t (*write_sec)(void *drv_globals, Q9_DevList *dev,
                          uint32_t lba, const uint8_t *buf);                // write 1 512-B sector
} Q9_RbfDrvDispatch;

#endif
