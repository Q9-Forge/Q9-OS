//-------------------------------------------------------------------------------------------------
// File:         q9m68k_dbg.h
//
// Description:  Constants of the debug and trace service Q$Q9Dbg: callcode, functions, filter
//               kinds, output modes. Only #defines, so it can be included anywhere; it does not
//               depend on q9m68k_trace.h (pure service interface).
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9DBG_H
#define Q9DBG_H

// Callcode of the configuration service. $71..$7F are not used by any known system module;
// $7F is the farthest from future standard codes.
#define Q9DBG_CALLCODE 0x7f

// Functions (D0.w)
#define Q9DBG_FN_VERSION      0  // version and capabilities
#define Q9DBG_FN_TRACE_ONOFF  1  // trace on/off, D1 = 0/1
#define Q9DBG_FN_MASK_SET     2  // set syscall mask, A0 = 32 bytes
#define Q9DBG_FN_MASK_GET     3  // get syscall mask, A0 = 32-byte target
#define Q9DBG_FN_FILTER_SET   4  // set filter, D1 = filter kind, D2 = value
#define Q9DBG_FN_LEVEL_SET    5  // set detail level/mode, D1 = level, D2 = output/mode
#define Q9DBG_FN_RING_READ    6  // read ring buffer, D3 = buffer number, D2 = max bytes, A0 = target
#define Q9DBG_FN_RING_CLEAR   7  // clear ring buffer, D3 = buffer number
#define Q9DBG_FN_IFUNC_MASK   8  // set internal function mask, A0 = mask

// Buffer numbers (0 = trace; a system log may follow)
#define Q9DBG_RING_TRACE 0

// Filter kinds for Q9DBG_FN_FILTER_SET (D1), equal to Q9TRACE_FILTER_* in q9m68k_trace.h.
#define Q9DBG_FILTER_PID       1
#define Q9DBG_FILTER_USER      2
#define Q9DBG_FILTER_PATH      3
#define Q9DBG_FILTER_FILEID    4
#define Q9DBG_FILTER_ERRORONLY 5
#define Q9DBG_FILTER_DETAIL    6

// Output for Q9DBG_FN_LEVEL_SET (D2)
#define Q9DBG_OUT_RINGBUF     0  // default: ring buffer only
#define Q9DBG_OUT_CONSOLE     1  // console (DUART) only
#define Q9DBG_OUT_BOTH        2  // both

#endif // Q9DBG_H
