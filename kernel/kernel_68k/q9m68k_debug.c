//-------------------------------------------------------------------------------------------------
// File:         q9m68k_debug.c
//
// Description:  Routing of kernel debug events. The first backend writes memory events through
//               the direct DUART console helper. The event interface is separate from the
//               memory services, so a ring buffer or pipe backend can replace the console
//               writer without changing the allocator.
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

#include "q9m68k_config.h"

typedef unsigned long Q9_u32;
typedef unsigned char Q9_u8;

#define Q9M_MEMTRACE_OP_REQUEST 1UL
#define Q9M_MEMTRACE_OP_RETURN  2UL
#define Q9M_MEMTRACE_OP_ALLOC   3UL
#define Q9M_MEMTRACE_OP_FREE    4UL
#define Q9M_MEMTRACE_OP_LARGEST 5UL
#define Q9M_MEMTRACE_OP_PROC_RELEASE 6UL
#define Q9M_MEMTRACE_OP_MODULE_LOAD  7UL

// Trace state in the free scratch area $16C0..$16F8 (between the Q$TLink cells and the memory
// owner table at $1710).
#define Q9M_MEMTRACE_ENABLED    0x16C0UL
#define Q9M_MEMTRACE_OP         0x16C4UL
#define Q9M_MEMTRACE_REQUEST    0x16C8UL
#define Q9M_MEMTRACE_ADDRESS    0x16CCUL
#define Q9M_MEMTRACE_SIZE       0x16D0UL
#define Q9M_MEMTRACE_ERROR      0x16D4UL
#define Q9M_MEMTRACE_HEAD       0x16D8UL
#define Q9M_MEMTRACE_NAME       0x16DCUL
#define Q9M_MEMTRACE_CONTEXT_HDR 0x16E0UL
#define Q9M_MEMTRACE_CAPTURE_OP  0x16E4UL
#define Q9M_MEMTRACE_CAPTURE_ADDR 0x16E8UL
#define Q9M_MEMTRACE_CAPTURE_SIZE 0x16ECUL
#define Q9M_MEMTRACE_CAPTURE_ERROR 0x16F0UL
#define Q9M_MEMTRACE_CAPTURED 0x16F4UL
#define Q9_D_PROC               0x004CUL
#define Q9M_PROCDESC_MODHDR     0x0038UL
#define Q9M_MH68K_NAME          0x000CUL

extern void Q9M_MemTraceConsoleBackend(void);

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_GetU32
// Description:  Reads a long from an absolute address.
// Parameter:    Q9_u32 address                   address
// Return:       Q9_u32                           value
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_GetU32(Q9_u32 address)
{
    return *(volatile Q9_u32 *)address;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SetU32
// Description:  Writes a long to an absolute address.
// Parameter:    Q9_u32 address                   address
//               Q9_u32 value                     value
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_SetU32(Q9_u32 address, Q9_u32 value)
{
    *(volatile Q9_u32 *)address = value;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModuleName
// Description:  Address of the name of a module (the name field is an offset from the module).
// Parameter:    Q9_u32 header                    module header, 0 = none
// Return:       Q9_u32                           name address, 0 if there is no usable name
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_ModuleName(Q9_u32 header)
{
    Q9_u32 nameOffset;

    if (header == 0UL)
        return 0UL;

    nameOffset = Q9M_GetU32(header + Q9M_MH68K_NAME);
    if (nameOffset == 0UL || nameOffset >= 0x10000UL)
        return 0UL;

    return header + nameOffset;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_CurrentProcessName
// Description:  Module name of the current process.
// Parameter:    none
// Return:       Q9_u32                           name address, 0 if there is no process
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_CurrentProcessName(void)
{
    Q9_u32 process = Q9M_GetU32(Q9_D_PROC);
    Q9_u32 header;

    if (process == 0UL)
        return 0UL;

    header = Q9M_GetU32(process + Q9M_PROCDESC_MODHDR);
    return Q9M_ModuleName(header);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MemTraceSetModule / Q9M_MemTraceClearModule
// Description:  Sets a temporary module context for early kernel work that runs before there
//               is a user process; clearing it returns to the current process.
// Parameter:    Q9_u32 header                    module header (set only)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_MemTraceSetModule(Q9_u32 header)
{
    Q9M_SetU32(Q9M_MEMTRACE_CONTEXT_HDR, header);
}

void Q9M_MemTraceClearModule(void)
{
    Q9M_SetU32(Q9M_MEMTRACE_CONTEXT_HDR, 0UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MemTraceBeginCapture / Q9M_MemTraceEndCapture
// Description:  While capturing, allocator events are only stored; the surrounding service
//               emits one event for the whole call, so one call stays on one line.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_MemTraceBeginCapture(void)
{
#if Q9M_MEMTRACE_COMPILETIME
    Q9M_SetU32(Q9M_MEMTRACE_CAPTURED, 1UL);
    Q9M_SetU32(Q9M_MEMTRACE_CAPTURE_OP, 0UL);
    Q9M_SetU32(Q9M_MEMTRACE_CAPTURE_ADDR, 0UL);
    Q9M_SetU32(Q9M_MEMTRACE_CAPTURE_SIZE, 0UL);
    Q9M_SetU32(Q9M_MEMTRACE_CAPTURE_ERROR, 0UL);
#endif
}

void Q9M_MemTraceEndCapture(void)
{
#if Q9M_MEMTRACE_COMPILETIME
    Q9M_SetU32(Q9M_MEMTRACE_CAPTURED, 0UL);
#endif
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MemTraceEmit
// Description:  Emits one memory event through the selected backend (or stores it while
//               capturing).
// Parameter:    Q9_u32 operation                 Q9M_MEMTRACE_OP_*
//               Q9_u32 requested                 requested size
//               Q9_u32 address                   block address
//               Q9_u32 size                      granted size
//               Q9_u32 error                     error number, 0 = none
//               Q9_u32 freeHead                  head of the free list
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_MemTraceEmit(Q9_u32 operation,
                      Q9_u32 requested,
                      Q9_u32 address,
                      Q9_u32 size,
                      Q9_u32 error,
                      Q9_u32 freeHead)
{
#if !Q9M_MEMTRACE_COMPILETIME
    (void)operation;
    (void)requested;
    (void)address;
    (void)size;
    (void)error;
    (void)freeHead;
    return;
#else
    if (Q9M_GetU32(Q9M_MEMTRACE_ENABLED) == 0UL)
        return;

    if (Q9M_GetU32(Q9M_MEMTRACE_CAPTURED) != 0UL && operation >= 3UL && operation <= 5UL) {
        Q9M_SetU32(Q9M_MEMTRACE_CAPTURE_OP, operation);
        Q9M_SetU32(Q9M_MEMTRACE_CAPTURE_ADDR, address);
        Q9M_SetU32(Q9M_MEMTRACE_CAPTURE_SIZE, size);
        Q9M_SetU32(Q9M_MEMTRACE_CAPTURE_ERROR, error);
        return;
    }

    Q9M_SetU32(Q9M_MEMTRACE_OP, operation);
    Q9M_SetU32(Q9M_MEMTRACE_REQUEST, requested);
    Q9M_SetU32(Q9M_MEMTRACE_ADDRESS, address);
    Q9M_SetU32(Q9M_MEMTRACE_SIZE, size);
    Q9M_SetU32(Q9M_MEMTRACE_ERROR, error);
    Q9M_SetU32(Q9M_MEMTRACE_HEAD, freeHead);
    if (Q9M_GetU32(Q9M_MEMTRACE_CONTEXT_HDR) != 0UL)
        Q9M_SetU32(Q9M_MEMTRACE_NAME,
                   Q9M_ModuleName(Q9M_GetU32(Q9M_MEMTRACE_CONTEXT_HDR)));
    else
        Q9M_SetU32(Q9M_MEMTRACE_NAME, Q9M_CurrentProcessName());
    Q9M_MemTraceConsoleBackend();
#endif
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MemTraceConfigure
// Description:  Switches the memory trace on or off at run time.
// Parameter:    Q9_u32 enabled                   nonzero = on
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_MemTraceConfigure(Q9_u32 enabled)
{
    Q9M_SetU32(Q9M_MEMTRACE_ENABLED, enabled != 0UL ? 1UL : 0UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MemTraceInit
// Description:  Switches the memory trace on during kernel start when it is compiled in.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_MemTraceInit(void)
{
#if Q9M_MEMTRACE_COMPILETIME
    Q9M_MemTraceConfigure(1UL);
#endif
}
