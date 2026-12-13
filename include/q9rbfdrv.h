//-------------------------------------------------------------------------------------------------
// File:         q9rbfdrv.h
//
// Description:  Interface between the Q9 32-bit RBF file manager (rbf32) and block device drivers
//               (e.g. rbata). When a block driver is first attached, RBF calls the driver's module
//               entry (exec) with EBX = drv_globals; the driver fills this dispatch table at
//               offset 0 of drv_static with position-independent runtime function pointers.
// Owner:        gud / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for Q9 32-bit block driver stack (step 2)                           | gud
// 26-12-13| 0.11| File manager module name rbf32                                           | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9RBFDRV_H
#define Q9RBFDRV_H

#include <stdint.h>
#include "q9io_32.h"
#include "q9driver.h"
#include "q9media.h"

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

/* Raw-only devices have no implicit filesystem. */
#define Q9_RAWDRV_MAGIC 0x5139524dU
typedef struct {
    Q9_RbfDrvDispatch base;
    uint32_t (*status)(void *, uint16_t, void *);
    uint32_t (*volume)(void *, struct q9a_driver_instance *, struct q9_volume_id *);
} Q9_RawDispatch;

#endif
