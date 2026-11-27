//-------------------------------------------------------------------------------------------------
// File:         q9m68k_setsys.c
//
// Description:  Q$SetSys (callcode $27): read or change a system global variable. The C library
//               reads variable $7C (minimum increment for its memory allocator) when it first
//               grows its heap; without a value it would divide by zero.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-27| 0.11| D_ProcSz = Q9M_PROCDESC_SIZE                                             | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Q$SetSys  in:  D0.l = variable (offset in the system globals), D1.w = size (1, 2 or 4; 0 is
//                taken as 4), D1 bit 31 set = read, D2.l = new value (write)
//           out: D2.l = previous value (read and write); error: carry set, D1.w = error number
//
// Rules:
// - Only variables this kernel really keeps can be read; any other gives $D0 (unknown
//   service). A clear failure is safer than a guessed value.
// - Only a super user (group 0) may write ($A4 otherwise). Writable are the minimum priority,
//   the maximum age and the three Q9 values below; another known variable gives $E1.
// - The list of variables and their state is in docs/KERNEL_SETSYS_VARIABLES.md.

#include "q9m68k_config.h"

typedef unsigned long Q9_u32;

// Minimum priority and maximum age live in the scheduler (q9m68k_sched.c).
extern Q9_u32 Q9M_SchedGetMinPty(void);
extern void   Q9M_SchedSetMinPty(Q9_u32 value);
extern Q9_u32 Q9M_SchedGetMaxAge(void);
extern void   Q9M_SchedSetMaxAge(Q9_u32 value);

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }

// Scratch cells for the assembler bridge; a test can point them to its own buffer.
#ifndef Q9M_SetSysScratch_VarCode
#define Q9M_SetSysScratch_VarCode 0x1644UL   // Q9_u32: D0.l in
#endif
#ifndef Q9M_SetSysScratch_Flags
#define Q9M_SetSysScratch_Flags   0x1648UL   // Q9_u32: D1.l in
#endif
#ifndef Q9M_SetSysScratch_Value
#define Q9M_SetSysScratch_Value   0x164CUL   // Q9_u32: D2.l in (write) / out
#endif
// $1650..$1663 belongs to Q9M_VMODUL_RETBUF (q9m68k_moddir.c); continue at $1664.
#ifndef Q9M_SetSysScratch_Error
#define Q9M_SetSysScratch_Error   0x1664UL   // Q9_u32: D1.w out on failure
#endif
#ifndef Q9M_SetSysScratch_Success
#define Q9M_SetSysScratch_Success 0x1668UL   // Q9_u32: 0 = failure, 1 = success
#endif

#define Q9M_SETSYS_GETFLAG 0x80000000UL

// Variables with a Q9 implementation.
#define Q9M_SETSYS_VAR_MINPTY          0x55EUL   // minimum priority (word), writable
#define Q9M_SETSYS_VAR_MAXAGE          0x560UL   // maximum age (word), writable
#define Q9M_SETSYS_VAR_PROCSZ          0x3E2UL   // size of a process descriptor (word)
#define Q9M_SETSYS_VAR_TSLICE_HDR      0x42EUL   // time slice (q9m68k_sysglob.h); $76 is an older code for it
#define Q9M_SETSYS_PROCSZ_VALUE        Q9M_PROCDESC_SIZE
#define Q9M_SETSYS_USER_OFF            0x14UL    // process descriptor: group in the high word
#define Q9M_ERR_PERMIT                 0x00A4UL  // no permission
#define Q9M_ERR_PARAM                  0x00E1UL  // bad parameter
#define Q9M_SETSYS_VAR_CSL_MALLOC_INCR 0x7CUL    // heap increment of the C library
#define Q9M_SETSYS_VAR_TCKSEC          0x28UL    // ticks per second
#define Q9M_SETSYS_VAR_TSLICE          0x76UL    // time slice
#define Q9M_SETSYS_DEFAULT_MALLOC_INCR 4096UL
#define Q9M_SETSYS_DEFAULT_TCKSEC      100UL
#define Q9M_SETSYS_DEFAULT_TSLICE      2UL

// System globals that may be read (not written). A host test points Q9M_SETSYS_ADDR to a fake
// global area. The tick count comes from the kernel's own counter.
#ifndef Q9M_SETSYS_ADDR
#define Q9M_SETSYS_ADDR(offset) ((Q9_u32)(offset))
#endif
#define Q9M_SETSYS_VAR_INIT       0x20UL
#define Q9M_SETSYS_VAR_COMPAT     0x2EUL
#define Q9M_SETSYS_VAR_SYSCONF    0x38UL
#define Q9M_SETSYS_VAR_MODDIR     0x3CUL
#define Q9M_SETSYS_VAR_PROC       0x4CUL
#define Q9M_SETSYS_VAR_SYSPRC     0x50UL
#define Q9M_SETSYS_VAR_FPROC      0x58UL
#define Q9M_SETSYS_VAR_SYSROM     0x64UL
#define Q9M_SETSYS_VAR_EXCJMP     0x68UL
#define Q9M_SETSYS_VAR_TOTRAM     0x6CUL
#define Q9M_SETSYS_VAR_SYSDIS     0x3A4UL
#define Q9M_SETSYS_VAR_USRDIS     0x3A8UL
#define Q9M_SETSYS_VAR_COMPAT2    0x3E0UL
#define Q9M_SETSYS_VAR_SYSDBG     0x59CUL
#define Q9M_SETSYS_VAR_TICKS      0x54UL
#define Q9M_SETSYS_TICKCOUNT_ADDR 0x1BE0UL

// Stored values; uninitialized storage only, because a system module has no initialized data.
static Q9_u32 Q9M_SetSysMallocIncrement;
static Q9_u32 Q9M_SetSysTickSeconds;
static Q9_u32 Q9M_SetSysTimeSlice;

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ReadSetSysReadonly
// Description:  Reads one of the read-only system globals.
// Parameter:    Q9_u32 varCode                   variable
//               Q9_u32 *outValue                 receives the value
// Return:       int                              1 if the variable is known, else 0
//-------------------------------------------------------------------------------------------------
static int Q9M_ReadSetSysReadonly(Q9_u32 varCode, Q9_u32 *outValue)
{
    Q9_u32 address;

    switch (varCode) {
    case Q9M_SETSYS_VAR_INIT:    address = Q9M_SETSYS_VAR_INIT; break;
    case Q9M_SETSYS_VAR_COMPAT:  address = Q9M_SETSYS_VAR_COMPAT; break;
    case Q9M_SETSYS_VAR_SYSCONF: address = Q9M_SETSYS_VAR_SYSCONF; break;
    case Q9M_SETSYS_VAR_MODDIR:  address = Q9M_SETSYS_VAR_MODDIR; break;
    case Q9M_SETSYS_VAR_PROC:    address = Q9M_SETSYS_VAR_PROC; break;
    case Q9M_SETSYS_VAR_SYSPRC:  address = Q9M_SETSYS_VAR_SYSPRC; break;
    case Q9M_SETSYS_VAR_FPROC:   address = Q9M_SETSYS_VAR_FPROC; break;
    case Q9M_SETSYS_VAR_SYSROM:  address = Q9M_SETSYS_VAR_SYSROM; break;
    case Q9M_SETSYS_VAR_EXCJMP:  address = Q9M_SETSYS_VAR_EXCJMP; break;
    case Q9M_SETSYS_VAR_TOTRAM:  address = Q9M_SETSYS_VAR_TOTRAM; break;
    case Q9M_SETSYS_VAR_SYSDIS:  address = Q9M_SETSYS_VAR_SYSDIS; break;
    case Q9M_SETSYS_VAR_USRDIS:  address = Q9M_SETSYS_VAR_USRDIS; break;
    case Q9M_SETSYS_VAR_COMPAT2: address = Q9M_SETSYS_VAR_COMPAT2; break;
    case Q9M_SETSYS_VAR_SYSDBG:  address = Q9M_SETSYS_VAR_SYSDBG; break;
    case Q9M_SETSYS_VAR_TICKS:
        *outValue = Q9M_GetU32(Q9M_SETSYS_ADDR(Q9M_SETSYS_TICKCOUNT_ADDR));
        return 1;
    default:
        return 0;
    }

    *outValue = Q9M_GetU32(Q9M_SETSYS_ADDR(address));
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_GetSetSysMallocIncrement / Q9M_GetSetSysTickSeconds /
//               Q9M_GetSetSysTimeSlice
// Description:  Current value of a stored variable; 0 (never set) gives the default.
// Parameter:    none
// Return:       Q9_u32                           value
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_GetSetSysMallocIncrement(void)
{
    if (Q9M_SetSysMallocIncrement == 0UL)
        Q9M_SetSysMallocIncrement = Q9M_SETSYS_DEFAULT_MALLOC_INCR;
    return Q9M_SetSysMallocIncrement;
}

static Q9_u32 Q9M_GetSetSysTickSeconds(void)
{
    if (Q9M_SetSysTickSeconds == 0UL)
        Q9M_SetSysTickSeconds = Q9M_SETSYS_DEFAULT_TCKSEC;
    return Q9M_SetSysTickSeconds;
}

static Q9_u32 Q9M_GetSetSysTimeSlice(void)
{
    if (Q9M_SetSysTimeSlice == 0UL)
        Q9M_SetSysTimeSlice = Q9M_SETSYS_DEFAULT_TSLICE;
    return Q9M_SetSysTimeSlice;
}

#define Q9M_ERR_UNKSVC 0x00D0UL   // unknown service: variable not kept by this kernel

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SetSysTruncate
// Description:  Cuts a value to the given size.
// Parameter:    Q9_u32 value                     value
//               Q9_u32 size                      1, 2 or 4 bytes
// Return:       Q9_u32                           cut value
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_SetSysTruncate(Q9_u32 value, Q9_u32 size)
{
    if (size == 1UL) return value & 0xFFUL;
    if (size == 2UL) return value & 0xFFFFUL;
    return value & 0xFFFFFFFFUL;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SetSysCallerIsSuper
// Description:  Tells whether the caller may change system globals (group 0). Without a running
//               process (kernel context) the answer is yes.
// Parameter:    none
// Return:       int                              1 if allowed, else 0
//-------------------------------------------------------------------------------------------------
static int Q9M_SetSysCallerIsSuper(void)
{
    Q9_u32 desc = Q9M_GetU32(Q9M_SETSYS_ADDR(Q9M_SETSYS_VAR_PROC));

    if (desc == 0UL)
        return 1;
    return (Q9M_GetU32(desc + Q9M_SETSYS_USER_OFF) & 0xFFFF0000UL) == 0UL;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcSetSys
// Description:  Q$SetSys (see the file header for the rules).
// Parameter:    Q9_u32 varCode                   variable (D0.l)
//               Q9_u32 flags                     size and read flag (D1.l)
//               Q9_u32 valueIn                   new value (D2.l, write)
//               Q9_u32 *outValue                 receives the previous value
//               Q9_u32 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcSetSys(Q9_u32 varCode, Q9_u32 flags, Q9_u32 valueIn, Q9_u32 *outValue, Q9_u32 *outError)
{
    Q9_u32 size = flags & 0xFFFFUL;
    Q9_u32 old = 0UL;
    int known = 1;
    int writable = 0;

    *outError = 0UL;
    *outValue = 0UL;

    if (size == 0UL)
        size = 4UL;
    if (size != 1UL && size != 2UL && size != 4UL) {
        *outError = Q9M_ERR_PARAM;
        return 0;
    }

    // Current value; writable = the value may be changed.
    if (varCode == Q9M_SETSYS_VAR_CSL_MALLOC_INCR) {
        old = Q9M_GetSetSysMallocIncrement(); writable = 1;
    } else if (varCode == Q9M_SETSYS_VAR_TCKSEC) {
        old = Q9M_GetSetSysTickSeconds(); writable = 1;
    } else if (varCode == Q9M_SETSYS_VAR_TSLICE || varCode == Q9M_SETSYS_VAR_TSLICE_HDR) {
        old = Q9M_GetSetSysTimeSlice(); writable = 1;
    } else if (varCode == Q9M_SETSYS_VAR_MINPTY) {
        old = Q9M_SchedGetMinPty(); writable = 1;
    } else if (varCode == Q9M_SETSYS_VAR_MAXAGE) {
        old = Q9M_SchedGetMaxAge(); writable = 1;
    } else if (varCode == Q9M_SETSYS_VAR_PROCSZ) {
        old = Q9M_SETSYS_PROCSZ_VALUE;
    } else if (Q9M_ReadSetSysReadonly(varCode, &old)) {
        // read-only system global
    } else {
        known = 0;
    }

    if (!known) {
        *outError = Q9M_ERR_UNKSVC;
        return 0;
    }

    if ((flags & Q9M_SETSYS_GETFLAG) != 0UL) {
        *outValue = Q9M_SetSysTruncate(old, size);
        return 1;
    }

    // Write.
    if (!Q9M_SetSysCallerIsSuper()) {
        *outError = Q9M_ERR_PERMIT;
        return 0;
    }
    if (!writable) {
        *outError = Q9M_ERR_PARAM;
        return 0;
    }
    valueIn = Q9M_SetSysTruncate(valueIn, size);
    if ((varCode == Q9M_SETSYS_VAR_CSL_MALLOC_INCR || varCode == Q9M_SETSYS_VAR_TCKSEC ||
         varCode == Q9M_SETSYS_VAR_TSLICE || varCode == Q9M_SETSYS_VAR_TSLICE_HDR) && valueIn == 0UL) {
        *outError = Q9M_ERR_UNKSVC;    // 0 makes no sense for these values
        return 0;
    }
    if (varCode == Q9M_SETSYS_VAR_CSL_MALLOC_INCR)
        Q9M_SetSysMallocIncrement = valueIn;
    else if (varCode == Q9M_SETSYS_VAR_TCKSEC)
        Q9M_SetSysTickSeconds = valueIn;
    else if (varCode == Q9M_SETSYS_VAR_TSLICE || varCode == Q9M_SETSYS_VAR_TSLICE_HDR)
        Q9M_SetSysTimeSlice = valueIn;
    else if (varCode == Q9M_SETSYS_VAR_MINPTY)
        Q9M_SchedSetMinPty(valueIn);
    else if (varCode == Q9M_SETSYS_VAR_MAXAGE)
        Q9M_SchedSetMaxAge(valueIn);
    *outValue = Q9M_SetSysTruncate(old, size);          // previous value
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSetSysImpl
// Description:  Bridge from the assembler entry to Q9M_ProcSetSys.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSetSysImpl(void)
{
    Q9_u32 varCode = Q9M_GetU32(Q9M_SetSysScratch_VarCode);
    Q9_u32 flags   = Q9M_GetU32(Q9M_SetSysScratch_Flags);
    Q9_u32 valueIn = Q9M_GetU32(Q9M_SetSysScratch_Value);
    Q9_u32 result  = 0UL;
    Q9_u32 error   = 0UL;
    int ok;

    ok = Q9M_ProcSetSys(varCode, flags, valueIn, &result, &error);
    Q9M_SetU32(Q9M_SetSysScratch_Value, result);
    Q9M_SetU32(Q9M_SetSysScratch_Error, error);
    Q9M_SetU32(Q9M_SetSysScratch_Success, (Q9_u32)ok);
}
