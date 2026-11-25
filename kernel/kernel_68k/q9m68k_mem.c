//-------------------------------------------------------------------------------------------------
// File:         q9m68k_mem.c
//
// Description:  Q$Mem (callcode $07, user state): size of the data area of the caller. Only
//               the information request (D0.l = 0) is supported; every request to resize the
//               data area fails with error $ED (no RAM). The process block is returned to the arena as a
//               whole (see q9m68k_procend.c), so shrinking it is not offered either.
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
//
// Q$Mem     in:  D0.l = new size, 0 = information request
//           out: D0.l = size of the data area, A1 = end of the data area (+1)
//           error: carry set, D1.w = error number
//
// Separate file, linked at the end: new code in an early file can push a 16-bit branch out of
// range (see q9m68k_nproc.c).

typedef unsigned long Q9_u32;

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }

// System globals: current process descriptor.
#ifndef Q9_D_PROC
#define Q9_D_PROC 0x04CUL
#endif

// Process descriptor: base and size of the primary process block. Set by Q9M_ProcFork
// (q9m68k_firstproc.c), updated by Q$Chain (q9m68k_chain.c), freed by Q$Exit
// (q9m68k_procend.c).
#ifndef Q9M_PROCDESC_ALLOCBASE_OFF
#define Q9M_PROCDESC_ALLOCBASE_OFF 0x1B0UL
#endif
#ifndef Q9M_PROCDESC_ALLOCSIZE_OFF
#define Q9M_PROCDESC_ALLOCSIZE_OFF 0x1B4UL
#endif

// Scratch cells for the assembler bridge (after Q9M_SemaWaitImplPtr at $1E70). A test can
// point them to its own buffer by defining them before the #include.
#ifndef Q9M_MemScratch_Request
#define Q9M_MemScratch_Request  0x1E74UL // Q9_u32: D0.l in
#endif
#ifndef Q9M_MemScratch_OutSize
#define Q9M_MemScratch_OutSize  0x1E78UL // Q9_u32: D0.l out
#endif
#ifndef Q9M_MemScratch_OutUpper
#define Q9M_MemScratch_OutUpper 0x1E7CUL // Q9_u32: A1 out
#endif
#ifndef Q9M_MemScratch_Error
#define Q9M_MemScratch_Error    0x1E80UL // Q9_u32: D1.w out on error
#endif
#ifndef Q9M_MemScratch_Ok
#define Q9M_MemScratch_Ok       0x1E84UL // Q9_u32: 0/1
#endif

#define Q9M_E_NORAM  0x00EDUL // no RAM available
#define Q9M_E_PRCID  0x00E0UL // illegal process id

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcMem
// Description:  Q$Mem for one process descriptor.
// Parameter:    Q9_u32 desc                      process descriptor, 0 = none
//               Q9_u32 requested                 D0.l of the caller, 0 = information request
//               Q9_u32 *outSize                  receives the data area size
//               Q9_u32 *outUpper                 receives the end of the data area (+1)
//               Q9_u32 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcMem(Q9_u32 desc, Q9_u32 requested,
                Q9_u32 *outSize, Q9_u32 *outUpper, Q9_u32 *outError)
{
    Q9_u32 base, size;

    *outSize  = 0UL;
    *outUpper = 0UL;
    *outError = 0UL;

    if (desc == 0UL) {
        *outError = Q9M_E_PRCID;
        return 0;
    }

    if (requested != 0UL) {     // resizing is not supported
        *outError = Q9M_E_NORAM;
        return 0;
    }

    base = Q9M_GetU32(desc + Q9M_PROCDESC_ALLOCBASE_OFF);
    size = Q9M_GetU32(desc + Q9M_PROCDESC_ALLOCSIZE_OFF);

    *outSize  = size;
    *outUpper = base + size;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysFMemImpl
// Description:  Bridge from the assembler entry to Q9M_ProcMem through the scratch cells.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysFMemImpl(void)
{
    Q9_u32 requested = Q9M_GetU32(Q9M_MemScratch_Request);
    Q9_u32 desc      = Q9M_GetU32(Q9_D_PROC);
    Q9_u32 size = 0UL, upper = 0UL, error = 0UL;
    int ok;

    ok = Q9M_ProcMem(desc, requested, &size, &upper, &error);

    Q9M_SetU32(Q9M_MemScratch_OutSize,  size);
    Q9M_SetU32(Q9M_MemScratch_OutUpper, upper);
    Q9M_SetU32(Q9M_MemScratch_Error,    error);
    Q9M_SetU32(Q9M_MemScratch_Ok,       (Q9_u32)ok);
}
