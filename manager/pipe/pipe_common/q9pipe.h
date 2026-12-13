//-------------------------------------------------------------------------------------------------
// File:         q9pipe.h
//
// Description:  32-bit Q9 Pipe File Manager (module "pipeman"): static storage layout with named and
//               anonymous in-memory ring-buffer channels, path descriptor extension and internal
//               declarations. Position-independent code without global variables.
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

#ifndef Q9PIPE_H
#define Q9PIPE_H

#define Q9PIPEX_BUF_SIZE    4096U       // ring buffer bytes per channel
#define Q9PIPEX_STATE_SIZE  2560U       // dispatch, ops and private manager
#define Q9PIPEX_PD_SIZE     128U        // path descriptor size (>= sizeof(Q9PIPEX_PathDesc))

#ifndef __ASSEMBLER__
#include <stdint.h>
#include "pipe.h"
#include "q9io_x86.h"
#include "q9fman_x86.h"

#pragma GCC visibility push(hidden)

typedef struct {
    Q9_FmDispatch dispatch;
    struct q9_pipe_ops ops;
    uint32_t manager[Q9_PIPE_STATE_SIZE / sizeof(uint32_t)];
} Q9PIPEX_State;

typedef struct {
    Q9_PathCom com;
    uint32_t endpoint;
} Q9PIPEX_PathDesc;
_Static_assert(sizeof(Q9PIPEX_State) <= Q9PIPEX_STATE_SIZE, "PIPEMAN globals");
_Static_assert(sizeof(Q9PIPEX_PathDesc) <= Q9PIPEX_PD_SIZE, "PIPEMAN path");

uint32_t q9pipex_kcall(void *block);
uint32_t q9pipex_dispatch(Q9PIPEX_State *st, uint32_t index, uint8_t *block, void *arg);

#pragma GCC visibility pop
#endif

#endif
