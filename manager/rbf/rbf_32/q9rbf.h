//-------------------------------------------------------------------------------------------------
// File:         q9rbf.h
//
// Description:  shared 32-bit Random Block File Manager (module "rbf", file rbf32): static
//               storage, path descriptor extension, standard Q9 RBF on-disk constants and internal
//               declarations. Position-independent code without global variables.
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
// 26-12-13| 0.11| Module rbf32; OS-9000 format, time epoch, cluster size, q9rbfx_kcall     | cla
// 26-12-13| 0.12| Module name rbf again, file name rbf32                                   | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9RBF_H
#define Q9RBF_H

#define Q9RBFX_STATE_SIZE   128U        // fm_static size (Q9_FmDispatch + reserved)
#define Q9RBFX_PD_SIZE      192U        // path descriptor size (>= sizeof(Q9RBFX_PathDesc))

#define Q9RBF_SEC_SIZE      512U        // logical/physical sector size in bytes
#define Q9RBF_DIR_ENT_SIZE  32U         // bytes per directory entry
#define Q9RBF_DIR_NAME_MAX  28U         // max filename characters
#define Q9RBF_FD_SEG_OFF    16U         // first segment entry offset in FD sector
#define Q9RBF_FD_SEG_SIZE   5U          // 3-byte BE LSN + 2-byte BE count
#define Q9RBF_FD_MAX_SEGS   96U         // max segment entries in 512-byte FD
#define Q9RBF_ATT_DIR       0x80U       // FD_ATT directory bit

#ifndef __ASSEMBLER__
#include <stdint.h>
#include "q9io_x86.h"
#include "q9fman_x86.h"
#include "q9rbfdrv.h"

#pragma GCC visibility push(hidden)

// Static storage of the module (offset 0 = Q9_FmDispatch).
typedef struct {
    Q9_FmDispatch dispatch;
    uint32_t reserved[8];
} Q9RBFX_State;

// Path descriptor extension for open RBF files and directories.
typedef struct {
    Q9_PathCom com;                     // common path descriptor header (88 bytes)
    uint32_t fd_lsn;                    // file descriptor LSN of this file/directory
    uint32_t file_size;                 // cached file size in bytes
    uint32_t file_pos;                  // current read/write byte offset
    uint32_t dd_tot;                    // volume total sectors (cached from LSN 0)
    uint32_t dd_map;                    // volume bitmap byte size (cached from LSN 0)
    uint32_t dd_dir;                    // volume root directory FD LSN
    uint8_t fd_att;                     // cached FD_ATT
    uint8_t is_dir;                     // 1 if directory
    uint8_t disk_format;                // 0 classic RBF, 1 OS-9000 little endian (times from
                                        // 1970), 2 the same with times from 1980 (rid_flags)
    uint8_t pad;
    uint32_t dd_cluster;                // classic: sectors per bitmap bit (DD_BIT), OS-9000: 1
} Q9RBFX_PathDesc;

uint32_t q9rbfx_drv_initcall(void *entry, void *drv_globals);
uint32_t q9rbfx_kcall(void *block);     // kernel service with a parameter block (port entry)
uint32_t q9rbfx_dispatch(Q9RBFX_State *st, uint32_t index, uint8_t *block, void *arg);

#pragma GCC visibility pop
#endif

#endif
