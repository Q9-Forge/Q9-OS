//-------------------------------------------------------------------------------------------------
// File:         q9scf_x86.h
//
// Description:  x86 Sequential Character File Manager (module "scf"): static storage layout,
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

#ifndef Q9SCF_X86_H
#define Q9SCF_X86_H

#define Q9SCFX_STATE_SIZE   128U        // static storage size of module "scf" (header data field)
#define Q9SCFX_PD_SIZE      256U        // minimum path descriptor size (Q9_PathCom + SCF options)

#ifndef __ASSEMBLER__
#include <stddef.h>
#include <stdint.h>
#include "q9io_x86.h"
#include "q9fman_x86.h"
#include "q9scfdrv_x86.h"

#pragma GCC visibility push(hidden)

// Static storage of the SCF file manager (at offset 0 = share 0: Q9_FmDispatch).
typedef struct {
    Q9_FmDispatch dispatch;             // dispatch table read by ioman_x86
    uint32_t reserved[8];
} Q9SCFX_State;

// SCF-specific fields appended directly after Q9_PathCom in each open path descriptor.
typedef struct {
    Q9_PathCom com;                     // common path descriptor header (88 bytes)
    uint8_t opt_echo;                   // 1 = echo input characters during ReadLn
    uint8_t opt_alf;                    // 1 = append LF after CR on output
    uint8_t opt_bs_erase;               // 1 = backspace erases on screen (BS SP BS)
    uint8_t opt_case;                   // 1 = convert lowercase to uppercase
    uint8_t opt_eor;                    // end-of-record character (default CR = 0x0D)
    uint8_t opt_bsp;                    // backspace character (default 0x08)
    uint8_t opt_del;                    // line-delete character (default 0x18 / Ctrl-X)
    uint8_t opt_eof;                    // end-of-file character (default 0x04 / Ctrl-D)
    uint8_t skip_lf;                    // 1 = swallow LF immediately following CR
    uint8_t pad[3];
} Q9SCFX_PathDesc;

// ---- assembler helpers (q9scf_x86_entry.S) ----
uint32_t q9scfx_kcall(void *block);
uint32_t q9scfx_drv_initcall(void *entry, void *drv_globals);

// ---- C entry points called from q9scf_x86_entry.S ----
uint32_t q9scfx_fm_init(Q9SCFX_State *st, void *const *entries);
uint32_t q9scfx_dispatch(Q9SCFX_State *st, uint32_t index, uint8_t *block, void *arg);

#pragma GCC visibility pop
#endif

#endif
