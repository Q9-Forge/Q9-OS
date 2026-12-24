//-------------------------------------------------------------------------------------------------
// File:         q9scf.h
//
// Description:  shared Sequential Character File Manager (module "scf"): static storage layout,
//               path descriptor extension and internal C/assembler declarations. Built with clang
//               as position-independent code without global variables.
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

#ifndef Q9SCF_H
#define Q9SCF_H

#define Q9SCFX_STATE_SIZE   128U        // static storage size of module "scf" (header data field)
#define Q9SCFX_PD_SIZE      960U        // minimum path descriptor size (Q9_PathCom + SCF options)

#ifndef __ASSEMBLER__
#include <stddef.h>
#include <stdint.h>
#include "q9io_32.h"
#include "q9io_abi.h"
#include "q9scf_options.h"
#include "q9fman_32.h"
#include "q9scfdrv.h"

#pragma GCC visibility push(hidden)

// Static storage of the SCF file manager (at offset 0 = share 0: Q9_FmDispatch).
typedef struct {
    Q9_FmDispatch dispatch;             // dispatch table read by the I/O manager
    uint32_t reserved[8];
} Q9SCFX_State;

// SCF-specific fields appended directly after Q9_PathCom in each open path descriptor.
typedef struct {
    Q9_PathCom com;                     // common path descriptor header (88 bytes)
    struct q9a_scf_path_options options;
    struct q9a_scf_lu_options unit;
    uint8_t skip_lf;
    struct q9_scf_preset preset;
} Q9SCFX_PathDesc;
_Static_assert(sizeof(Q9SCFX_PathDesc) <= Q9SCFX_PD_SIZE, "SCF descriptor too small");

// ---- assembler helpers (port entry code) ----
uint32_t q9scfx_kcall(void *block);
uint32_t q9scfx_drv_initcall(void *entry, void *drv_globals);

// ---- C entry points called from port entry code ----
uint32_t q9scfx_fm_init(Q9SCFX_State *st, void *const *entries);
uint32_t q9scfx_dispatch(Q9SCFX_State *st, uint32_t index, uint8_t *block, void *arg);

#pragma GCC visibility pop
#endif

#endif
