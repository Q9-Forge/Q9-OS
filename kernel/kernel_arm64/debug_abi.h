//-------------------------------------------------------------------------------------------------
// File:         debug_abi.h
//
// Description:  Versioned native ARM64 user-debug service interface.
// Owner:        cla / afoe
// Version:      1.1
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 1.0 | Initial interface                                                        | cla
// 26-12-05| 1.1 | Clarify native Q9-System interface                                        | luc
//---------+-----+--------------------------------------------------------------------------+------
#ifndef Q9A_DEBUG_ABI_H
#define Q9A_DEBUG_ABI_H
#include <stdint.h>
#define Q9A_DEBUG 0xf8U
#define Q9A_DEBUG_ABI 1U
#define Q9A_DEBUG_BREAKPOINTS 4U
#define Q9A_DEBUG_TRANSFER 4096U
enum q9a_debug_operation {
    Q9DBG_SPAWN, Q9DBG_STATUS, Q9DBG_READ, Q9DBG_WRITE, Q9DBG_REGISTER,
    Q9DBG_BREAK, Q9DBG_CLEAR, Q9DBG_CONTINUE, Q9DBG_STEP, Q9DBG_KILL, Q9DBG_PAUSE
};
enum q9a_debug_reason { Q9DBG_ENTRY=1, Q9DBG_BREAKPOINT, Q9DBG_STEPPED, Q9DBG_FAULT, Q9DBG_PAUSED };
struct q9a_debug_request { uint32_t operation,pid;uint64_t address,buffer,length,value; };
struct q9a_debug_registers { uint64_t x[31],sp,pc,pstate; };
struct q9a_debug_status {
    uint32_t abi,pid,state,reason,status,stopped;
    uint64_t image,image_size,data,data_size,stack,stack_size,syndrome,far;
    struct q9a_debug_registers registers;
    uint64_t breakpoints[Q9A_DEBUG_BREAKPOINTS];
};
#endif
