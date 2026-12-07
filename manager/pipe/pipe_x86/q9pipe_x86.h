//-------------------------------------------------------------------------------------------------
// File:         q9pipe_x86.h
//
// Description:  x86 Pipe File Manager (module "pipeman"): static storage layout with named and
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

#ifndef Q9PIPE_X86_H
#define Q9PIPE_X86_H

#define Q9PIPEX_MAX_CHANS   8U          // simultaneous pipe channels
#define Q9PIPEX_NAME_MAX    32U         // max channel name length
#define Q9PIPEX_BUF_SIZE    4096U       // ring buffer bytes per channel
#define Q9PIPEX_STATE_SIZE  256U        // fm_static size (dispatch + channel table)
#define Q9PIPEX_PD_SIZE     128U        // path descriptor size (>= sizeof(Q9PIPEX_PathDesc))

#ifndef __ASSEMBLER__
#include <stdint.h>
#include "q9io_x86.h"
#include "q9fman_x86.h"

#pragma GCC visibility push(hidden)

// One dynamically allocated pipe channel (ring buffer + reader/writer counts).
typedef struct {
    char name[Q9PIPEX_NAME_MAX];        // empty for anonymous channel
    uint32_t named;                     // 1 if named (/pipe/<name>)
    uint32_t readers;                   // open read-capable paths on this channel
    uint32_t writers;                   // open write-capable paths on this channel
    uint32_t head;                      // write offset
    uint32_t tail;                      // read offset
    uint32_t count;                     // buffered bytes (0..Q9PIPEX_BUF_SIZE)
    uint8_t buf[Q9PIPEX_BUF_SIZE];      // ring buffer data
} Q9PIPEX_Chan;

// Static storage of module "pipeman" (offset 0 = Q9_FmDispatch).
typedef struct {
    Q9_FmDispatch dispatch;
    Q9PIPEX_Chan *chans[Q9PIPEX_MAX_CHANS];
} Q9PIPEX_State;

// Path descriptor extension for pipe paths.
typedef struct {
    Q9_PathCom com;
    Q9PIPEX_Chan *chan;                 // attached pipe channel
    uint32_t is_reader;                 // 1 if counted in chan->readers
    uint32_t is_writer;                 // 1 if counted in chan->writers
} Q9PIPEX_PathDesc;

uint32_t q9pipex_kcall(void *block);
uint32_t q9pipex_dispatch(Q9PIPEX_State *st, uint32_t index, uint8_t *block, void *arg);

#pragma GCC visibility pop
#endif

#endif
