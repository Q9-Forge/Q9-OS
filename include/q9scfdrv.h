//-------------------------------------------------------------------------------------------------
// File:         q9scfdrv.h
//
// Description:  Interface between the Q9 32-bit SCF file manager and character device drivers.
//               When a driver is first attached, SCF calls the driver's module entry (exec) with
//               EBX = drv_globals; the driver fills this dispatch table at the start of its
//               static storage (drv_static, share = 0) with position-independent runtime entry
//               addresses. All driver callbacks use plain cdecl with drv_globals as first
//               argument so drivers need no global variables or absolute relocations.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for Q9 32-bit SCF driver stack                         | gud
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9SCFDRV_H
#define Q9SCFDRV_H

#include <stdint.h>
#include "q9io_32.h"

#define Q9_SCFDRV_MAGIC     0x51395344U     // "Q9SD"
/* Q9_ScfDrvStatus with one open path. Dup and fork references allowed. */
#define Q9_SCFDRV_EXCLUSIVE_MAGIC 0x51395346U
#define Q9_SCFDRV_AGAIN     (-1)            // no input byte available yet
#define Q9_SCFDRV_EOF       (-2)            // end of file (e.g. null device)

// Character driver dispatch table placed at offset 0 of drv_static.
typedef struct {
    uint32_t magic;                                                         // Q9_SCFDRV_MAGIC
    uint32_t (*init)(void *drv_globals, Q9_DevList *dev);                   // first attach
    uint32_t (*term)(void *drv_globals, Q9_DevList *dev);                   // last detach
    int32_t  (*read_byte)(void *drv_globals, Q9_DevList *dev);              // 0..255, AGAIN, EOF
    uint32_t (*write_byte)(void *drv_globals, Q9_DevList *dev, uint8_t ch); // send one byte
    int32_t  (*ready_count)(void *drv_globals, Q9_DevList *dev);            // >= 0 bytes, or EOF
} Q9_ScfDrvDispatch;

// Optional status extension. Original drivers retain the six-word ABI.
#define Q9_SCFDRV_STATUS_MAGIC 0x51395345U
typedef struct {
    Q9_ScfDrvDispatch base;
    uint32_t (*getstat)(void *, Q9_DevList *, uint16_t, void *);
} Q9_ScfDrvStatus;

#endif
