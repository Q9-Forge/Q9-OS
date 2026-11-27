//-------------------------------------------------------------------------------------------------
// File:         q9m68k_ssvc.c
//
// Description:  Q$SSvc (callcode $32, system state): installs service routines from a table,
//               typically the first call of a system module such as the I/O manager.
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
// 26-11-27| 0.11| I/O services: system-state routines ($80xx) kept for system state       | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Q$SSvc    in:  A1 = service table, A3 = data pointer passed in A3 to every routine installed
//           out: nothing; error: carry set, D1.w = error number (practically never)
//
// Table: word pairs {code, offset}, ended by -1. The routine is at (address of the code word)
// + offset + 4. Bit 15 of the code word installs the routine in the system-state table only;
// without it both tables (system and user state) get it. The low 8 bits are the service
// number. Each dispatch table has a second half at +$400 with one data pointer per service;
// the dispatcher loads it into A3 before it enters the routine.
//
// Q$SSvc itself is entered in both tables by q9m68k_cinit.c. The trap dispatcher takes the
// system-state table for a TRAP from system state (the caller is a service itself, see
// Q9M_TrapDispatch); every process runs in supervisor mode, so the CPU state cannot tell.
// Pointers are not validated; a bad table can only damage the dispatch tables.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;

#ifndef Q9_D_USRDIS
#define Q9_D_USRDIS 0x3A8UL
#endif
#ifndef Q9_D_SYSDIS
#define Q9_D_SYSDIS 0x3A4UL
#endif

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ReadHdrU16BE
// Description:  Reads a big-endian word from module data byte by byte.
// Parameter:    Q9_u32 addr                      address
// Return:       Q9_u16                           value
//-------------------------------------------------------------------------------------------------
static Q9_u16 Q9M_ReadHdrU16BE(Q9_u32 addr)
{
    const unsigned char *p = (const unsigned char *)addr;
    return (Q9_u16)((p[0] << 8) | p[1]);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_IsKernelService
// Description:  Tells whether a service belongs to the kernel itself. A system module may pass a
//               broad table, but it must not replace these with its own routines. Q$Panic ($5E)
//               is not in the list: an extension module may install a panic service.
// Parameter:    Q9_u32 code                      service number
// Return:       int                              nonzero for kernel services
//-------------------------------------------------------------------------------------------------
static int Q9M_IsKernelService(Q9_u32 code)
{
    switch (code) {
    case 0x00UL: case 0x02UL: case 0x03UL: case 0x04UL:
    case 0x06UL: case 0x08UL: case 0x0AUL: case 0x0CUL:
    case 0x10UL: case 0x15UL: case 0x21UL: case 0x27UL:
    case 0x28UL: case 0x29UL: case 0x2AUL: case 0x2EUL:
    case 0x30UL: case 0x31UL: case 0x32UL: case 0x37UL:
    case 0x38UL: case 0x58UL: case 0x5AUL: case 0x5CUL:
    case 0x82UL: case 0x84UL: case 0x88UL: case 0x89UL: case 0x8AUL: case 0x8BUL: case 0x8CUL: case 0x8DUL: case 0x8EUL: case 0x8FUL: case 0x92UL:
        return 1;
    default:
        return 0;
    }
}

// Marker table, one byte per service: 1 = installed by an external module. External routines
// expect A4 = current process descriptor on entry, the kernel's own do not; Q9M_TrapDispatch
// (q9m68k_entry.a) sets A4 only for the marked ones. Like the dispatch tables, the addresses
// can be pointed to a test buffer by defining them before the #include.
#ifndef Q9M_SSVC_EXTERNAL_BASE
#define Q9M_SSVC_EXTERNAL_BASE 0x1400UL
#endif
#ifndef Q9M_SSVC_IOPEN_ROUTINE_ADDR
#define Q9M_SSVC_IOPEN_ROUTINE_ADDR 0x1F74UL
#endif
#ifndef Q9M_SSVC_IREAD_ROUTINE_ADDR
#define Q9M_SSVC_IREAD_ROUTINE_ADDR 0x1F78UL
#endif
#ifndef Q9M_SSVC_ICLOSE_ROUTINE_ADDR
#define Q9M_SSVC_ICLOSE_ROUTINE_ADDR 0x1F7CUL
#endif
// Manager routine per I/O service $80..$92 (19 entries, $1F94..$1FDF). Q9M_TrapDispatch passes
// every path service on a path owned by the manager to this routine.
#ifndef Q9M_SSVC_MGR_TABLE_ADDR
#define Q9M_SSVC_MGR_TABLE_ADDR 0x1F94UL
#endif
// Manager routine per I/O service for a TRAP from system state (system path numbers), 19
// entries ($211C..$2167): the $80xx entry of the service table, else its plain entry.
#ifndef Q9M_SSVC_MGR_SYS_TABLE_ADDR
#define Q9M_SSVC_MGR_SYS_TABLE_ADDR 0x211CUL
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcSSvc
// Description:  Walks a service table and installs every entry. Kernel services keep their
//               slots; for the I/O services the routine of the manager is kept beside the
//               kernel's (only from the user-state entry, see below).
// Parameter:    Q9_u32 tablePtr                  service table (A1)
//               Q9_u32 dataPtr                   data pointer (A3)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_ProcSSvc(Q9_u32 tablePtr, Q9_u32 dataPtr)
{
    Q9_u32 sysdisBase = Q9M_GetU32(Q9_D_SYSDIS);
    Q9_u32 usrdisBase = Q9M_GetU32(Q9_D_USRDIS);
    Q9_u32 entryAddr = tablePtr;

    for (;;) {
        Q9_u16 codeword = Q9M_ReadHdrU16BE(entryAddr);
        Q9_u16 rawOffset;
        Q9_u32 signExtOffset;
        Q9_u32 routineAddr;
        Q9_u32 realCode;
        int sysTrapOnly;

        if (codeword == 0xFFFFU)   // -1: end of the table
            break;

        rawOffset = Q9M_ReadHdrU16BE(entryAddr + 2UL);
        // Sign extension without assumptions about the width of short/int on the host.
        signExtOffset = (rawOffset & 0x8000U) ? (0xFFFF0000UL | (Q9_u32)rawOffset) : (Q9_u32)rawOffset;

        realCode   = (Q9_u32)(codeword & 0x00FFU);
        sysTrapOnly = (codeword & 0x8000U) != 0;

        routineAddr = entryAddr + signExtOffset + 4UL;

        if (Q9M_IsKernelService(realCode)) {
            // Kernel slots stay as installed by the C initialization. A manager may list an
            // I/O service twice: the plain entry serves user state (process path numbers), the
            // system-state entry ($80xx) works on system path numbers (it neither enters the
            // process path table nor returns a process path number). The trap path takes the
            // system-state routine for a TRAP from system state; without one, the plain entry
            // serves both.
            if (realCode >= 0x80UL && realCode <= 0x92UL) {
                Q9_u32 sysCell = Q9M_SSVC_MGR_SYS_TABLE_ADDR + (realCode - 0x80UL) * 4UL;

                Q9M_SetU32(sysdisBase + 0x400UL + realCode * 4UL, dataPtr);
                if (sysTrapOnly) {
                    Q9M_SetU32(sysCell, routineAddr);
                    entryAddr += 4UL;
                    continue;
                }
                if (Q9M_GetU32(sysCell) == 0)
                    Q9M_SetU32(sysCell, routineAddr);
                Q9M_SetU32(Q9M_SSVC_MGR_TABLE_ADDR + (realCode - 0x80UL) * 4UL, routineAddr);
                Q9M_SetU32(usrdisBase + 0x400UL + realCode * 4UL, dataPtr);
            }
            if (sysTrapOnly) {
                entryAddr += 4UL;
                continue;
            }
            if (realCode == 0x84UL) {
                // The kernel's open stays the default (e.g. for /term); the manager's routine and
                // data pointer are kept for paths the kernel passes on to the manager.
                Q9M_SetU32(Q9M_SSVC_IOPEN_ROUTINE_ADDR, routineAddr);
                Q9M_SetU32(usrdisBase + 0x400UL + realCode * 4UL, dataPtr);
            }
            if (realCode == 0x89UL) {
                // Read on a path opened by the manager goes to the manager's routine.
                Q9M_SetU32(Q9M_SSVC_IREAD_ROUTINE_ADDR, routineAddr);
                Q9M_SetU32(usrdisBase + 0x400UL + realCode * 4UL, dataPtr);
            }
            if (realCode == 0x8FUL) {
                // Close on a path opened by the manager, same rule.
                Q9M_SetU32(Q9M_SSVC_ICLOSE_ROUTINE_ADDR, routineAddr);
                Q9M_SetU32(usrdisBase + 0x400UL + realCode * 4UL, dataPtr);
            }
            entryAddr += 4UL;
            continue;
        }

        *(volatile unsigned char *)(Q9M_SSVC_EXTERNAL_BASE + realCode) = 1U;

        Q9M_SetU32(sysdisBase + realCode * 4UL, routineAddr);
        Q9M_SetU32(sysdisBase + 0x400UL + realCode * 4UL, dataPtr);

        if (!sysTrapOnly) {
            Q9M_SetU32(usrdisBase + realCode * 4UL, routineAddr);
            Q9M_SetU32(usrdisBase + 0x400UL + realCode * 4UL, dataPtr);
        }

        entryAddr += 4UL;   // next entry {code, offset}
    }
}

// Scratch cells for Q9M_SysFSSvc (q9m68k_entry.a), after the Q$SRtMem cells
// (q9m68k_sysmem.c).
#ifndef Q9M_SSVC_SCRATCH_TABLEPTR
#define Q9M_SSVC_SCRATCH_TABLEPTR 0x134CUL   // Q9_u32: A1 in
#endif
#ifndef Q9M_SSVC_SCRATCH_DATAPTR
#define Q9M_SSVC_SCRATCH_DATAPTR  0x1350UL   // Q9_u32: A3 in
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSSvcImpl
// Description:  Bridge from the assembler entry of Q$SSvc to Q9M_ProcSSvc.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSSvcImpl(void)
{
    Q9_u32 tablePtr = Q9M_GetU32(Q9M_SSVC_SCRATCH_TABLEPTR);
    Q9_u32 dataPtr  = Q9M_GetU32(Q9M_SSVC_SCRATCH_DATAPTR);

    Q9M_ProcSSvc(tablePtr, dataPtr);
}
