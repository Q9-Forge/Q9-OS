//-------------------------------------------------------------------------------------------------
// File:         q9m68k_sysmem.c
//
// Description:  System memory services Q$SRqMem (callcode $28) and Q$SRtMem (callcode $29) on
//               top of the arena (q9m68k_arena.c), the owner table that returns a process's
//               blocks at Q$Exit, and Q$Trans (callcode $60).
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
// 26-11-26| 0.11| Q9M_SysSRqMemUntrack: blocks of system code are not owned by a process   | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Q$SRqMem  in:  D0.l = bytes wanted (-1 = the largest free block as a whole)
//           out: D0.l = bytes granted (rounded up to 16), A2 = block
//           error: carry set, D1.w = $CF (memory full) or $ED (no RAM)
// Q$SRtMem  in:  D0.l = bytes, A2 = block; the size is rounded like at allocation
//           out: nothing
// Q$Trans   in:  D0.l = block size, D1.l = direction (0 = local to bus, 1 = bus to local),
//                A0 = block
//           out: D0.l = size, A0 = address (translated)
//
// - Blocks of a process are noted in a fixed table of 32 entries and returned at Q$Exit. Only
//   a TRAP from user state makes the current process the owner (the entry calls
//   Q9M_SysSRqMemUntrack otherwise): system code (file managers, drivers, the I/O manager)
//   allocates for the system, and such blocks must outlive the process that was current.
//   Callers in system state own their blocks themselves.
// - Q$SRtMem does not validate the pointer (there is no hidden allocation header); a bad
//   pointer damages the free list as a direct C call would.
// - Blocks always start on an even boundary (granularity 16).

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;

extern void Q9M_MemTraceEmit(Q9_u32 operation,
                             Q9_u32 requested,
                             Q9_u32 address,
                             Q9_u32 size,
                             Q9_u32 error,
                             Q9_u32 freeHead);
extern void Q9M_MemTraceBeginCapture(void);
extern void Q9M_MemTraceEndCapture(void);

#define Q9M_MEMTRACE_OP_REQUEST 1UL
#define Q9M_MEMTRACE_OP_RETURN  2UL
#ifndef Q9_D_FREEMEM
#define Q9_D_FREEMEM            0x0404UL
#endif
#ifndef Q9_D_PROC
#define Q9_D_PROC               0x004CUL
#endif

extern Q9_u32 Q9M_AllocMem(Q9_u32 requestedSize);      // q9m68k_arena.c
extern void   Q9M_FreeMem(Q9_u32 addr, Q9_u32 size);   // q9m68k_arena.c
extern Q9_u32 Q9M_AllocLargest(Q9_u32 *outSize);       // q9m68k_arena.c

#define Q9M_ALLOC_GRANULARITY 16UL   // same as q9m68k_arena.c

// Owner table: 32 entries {owner, address, size} of 12 bytes, followed by a magic long that
// tells whether the table has been initialized.
#define Q9M_MEMOWNER_SLOTS 32UL
#ifndef Q9M_MEMOWNER_BASE
#define Q9M_MEMOWNER_BASE  0x1710UL
#endif
#define Q9M_MEMOWNER_STRIDE 12UL
#define Q9M_MEMOWNER_MAGIC (Q9M_MEMOWNER_BASE + Q9M_MEMOWNER_SLOTS * Q9M_MEMOWNER_STRIDE)
#define Q9M_MEMOWNER_OWNER(i) (Q9M_MEMOWNER_BASE + (i) * Q9M_MEMOWNER_STRIDE)
#define Q9M_MEMOWNER_ADDR(i)  (Q9M_MEMOWNER_OWNER(i) + 4UL)
#define Q9M_MEMOWNER_SIZE(i)  (Q9M_MEMOWNER_OWNER(i) + 8UL)

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_RoundUp16
// Description:  Rounds a size up to the allocation granularity (16 bytes).
// Parameter:    Q9_u32 n                         size in bytes
// Return:       Q9_u32                           rounded size
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_RoundUp16(Q9_u32 n)
{
    return (n + (Q9M_ALLOC_GRANULARITY - 1)) & ~(Q9_u32)(Q9M_ALLOC_GRANULARITY - 1);
}

#define Q9M_E_MEMFUL  0x00CFU   // memory full
#define Q9M_E_NORAM   0x00EDU   // no RAM available

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
static Q9_u16 Q9M_GetU16(Q9_u32 addr) { return *(volatile Q9_u16 *)addr; }
static void   Q9M_SetU16(Q9_u32 addr, Q9_u16 value) { *(volatile Q9_u16 *)addr = value; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcMemTrackInit
// Description:  Clears the owner table and sets its magic.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_ProcMemTrackInit(void)
{
    Q9_u32 i;

    for (i = 0; i < Q9M_MEMOWNER_SLOTS; ++i) {
        Q9M_SetU32(Q9M_MEMOWNER_OWNER(i), 0UL);
        Q9M_SetU32(Q9M_MEMOWNER_ADDR(i), 0UL);
        Q9M_SetU32(Q9M_MEMOWNER_SIZE(i), 0UL);
    }
    Q9M_SetU32(Q9M_MEMOWNER_MAGIC, 0x514D454DU);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcMemTrackEnsure
// Description:  Initializes the block owner table on first use (its marker long is not set yet).
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ProcMemTrackEnsure(void)
{
    if (Q9M_GetU32(Q9M_MEMOWNER_MAGIC) != 0x514D454DU)
        Q9M_ProcMemTrackInit();
}

#if !defined(Q9M_TEST_HOST)
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcMemTrackAdd / Q9M_ProcMemTrackRemove
// Description:  Notes a block of a process in the owner table / removes it again. A full table
//               leaves the block untracked.
// Parameter:    Q9_u32 owner                     process descriptor (add only)
//               Q9_u32 addr, size                block
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ProcMemTrackAdd(Q9_u32 owner, Q9_u32 addr, Q9_u32 size)
{
    Q9_u32 i;

    if (owner == 0UL || addr == 0UL || size == 0UL)
        return;

    for (i = 0; i < Q9M_MEMOWNER_SLOTS; ++i) {
        if (Q9M_GetU32(Q9M_MEMOWNER_OWNER(i)) == 0UL) {
            Q9M_SetU32(Q9M_MEMOWNER_OWNER(i), owner);
            Q9M_SetU32(Q9M_MEMOWNER_ADDR(i), addr);
            Q9M_SetU32(Q9M_MEMOWNER_SIZE(i), size);
            return;
        }
    }
}

static void Q9M_ProcMemTrackRemove(Q9_u32 addr, Q9_u32 size)
{
    Q9_u32 i;

    for (i = 0; i < Q9M_MEMOWNER_SLOTS; ++i) {
        if (Q9M_GetU32(Q9M_MEMOWNER_ADDR(i)) == addr &&
            Q9M_GetU32(Q9M_MEMOWNER_SIZE(i)) == size) {
            Q9M_SetU32(Q9M_MEMOWNER_OWNER(i), 0UL);
            Q9M_SetU32(Q9M_MEMOWNER_ADDR(i), 0UL);
            Q9M_SetU32(Q9M_MEMOWNER_SIZE(i), 0UL);
            return;
        }
    }
}
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcMemReleaseAll
// Description:  Returns all noted blocks of a process to the arena (Q$Exit).
// Parameter:    Q9_u32 owner                     process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_ProcMemReleaseAll(Q9_u32 owner)
{
    Q9_u32 i;
    Q9_u32 addr;
    Q9_u32 size;

    if (owner == 0UL)
        return;

    Q9M_ProcMemTrackEnsure();

    for (i = 0; i < Q9M_MEMOWNER_SLOTS; ++i) {
        if (Q9M_GetU32(Q9M_MEMOWNER_OWNER(i)) != owner)
            continue;

        addr = Q9M_GetU32(Q9M_MEMOWNER_ADDR(i));
        size = Q9M_GetU32(Q9M_MEMOWNER_SIZE(i));
        Q9M_SetU32(Q9M_MEMOWNER_OWNER(i), 0UL);
        Q9M_SetU32(Q9M_MEMOWNER_ADDR(i), 0UL);
        Q9M_SetU32(Q9M_MEMOWNER_SIZE(i), 0UL);
        if (addr != 0UL && size != 0UL)
            Q9M_FreeMem(addr, size);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcSRqMem
// Description:  Q$SRqMem. 0xFFFFFFFF (D0.l = -1) hands out the largest free block; an empty
//               arena then gives "no RAM" (there is no request size to compare with).
// Parameter:    Q9_u32 requestedSize             bytes wanted
//               Q9_u32 *outAddr                  receives the block
//               Q9_u32 *outSize                  receives the bytes granted
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcSRqMem(Q9_u32 requestedSize, Q9_u32 *outAddr, Q9_u32 *outSize, Q9_u16 *outError)
{
    Q9_u32 addr;
    Q9_u32 size;

#if !defined(Q9M_TEST_HOST)
    Q9M_ProcMemTrackEnsure();
#endif

    if (requestedSize == 0xFFFFFFFFUL) {
        Q9M_MemTraceBeginCapture();
        addr = Q9M_AllocLargest(&size);
        Q9M_MemTraceEndCapture();
        if (addr == 0) {
            *outError = (Q9_u16)Q9M_E_NORAM;
            Q9M_MemTraceEmit(Q9M_MEMTRACE_OP_REQUEST, requestedSize, 0UL, 0UL,
                             (Q9_u32)Q9M_E_NORAM, Q9M_GetU32(Q9_D_FREEMEM));
            return 0;
        }
    } else {
        size = Q9M_RoundUp16(requestedSize);
        Q9M_MemTraceBeginCapture();
        addr = Q9M_AllocMem(requestedSize);
        Q9M_MemTraceEndCapture();
        if (addr == 0) {
            *outError = (Q9_u16)Q9M_E_MEMFUL;
            Q9M_MemTraceEmit(Q9M_MEMTRACE_OP_REQUEST, requestedSize, 0UL, 0UL,
                             (Q9_u32)Q9M_E_MEMFUL, Q9M_GetU32(Q9_D_FREEMEM));
            return 0;
        }
    }

    *outAddr = addr;
    *outSize = size;
#if !defined(Q9M_TEST_HOST)
    Q9M_ProcMemTrackAdd(Q9M_GetU32(Q9_D_PROC), addr, size);
#endif
    Q9M_MemTraceEmit(Q9M_MEMTRACE_OP_REQUEST, requestedSize, addr, size, 0UL,
                     Q9M_GetU32(Q9_D_FREEMEM));
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcSRtMem
// Description:  Q$SRtMem: rounds like Q9M_ProcSRqMem and returns the block. Address and size
//               0 release all blocks of the current process (kernel-internal use).
// Parameter:    Q9_u32 addr                      block
//               Q9_u32 size                      bytes
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_ProcSRtMem(Q9_u32 addr, Q9_u32 size)
{
    Q9_u32 roundedSize = Q9M_RoundUp16(size);
#if !defined(Q9M_TEST_HOST)
    if (addr == 0UL && size == 0UL) {
        Q9M_ProcMemReleaseAll(Q9M_GetU32(Q9_D_PROC));
        return;
    }
#endif
#if !defined(Q9M_TEST_HOST)
    Q9M_ProcMemTrackRemove(addr, roundedSize);
#endif
    Q9M_MemTraceBeginCapture();
    Q9M_FreeMem(addr, roundedSize);
    Q9M_MemTraceEndCapture();
    Q9M_MemTraceEmit(Q9M_MEMTRACE_OP_RETURN, size, addr, roundedSize, 0UL,
                     Q9M_GetU32(Q9_D_FREEMEM));
}

// Scratch cells for Q9M_SysFSRqMem/Q9M_SysFSRtMem (q9m68k_entry.a), after the sleep cells
// ($1328..$1330, q9m68k_procsleep.c).
#ifndef Q9M_SRQMEM_SCRATCH_SIZEIN
#define Q9M_SRQMEM_SCRATCH_SIZEIN  0x1330UL   // Q9_u32: D0.l in (Q$SRqMem)
#endif
#ifndef Q9M_SRQMEM_SCRATCH_ADDR
#define Q9M_SRQMEM_SCRATCH_ADDR    0x1334UL   // Q9_u32: A2 out (success)
#endif
#ifndef Q9M_SRQMEM_SCRATCH_SIZEOUT
#define Q9M_SRQMEM_SCRATCH_SIZEOUT 0x1338UL   // Q9_u32: D0.l out (success)
#endif
#ifndef Q9M_SRQMEM_SCRATCH_ERROR
#define Q9M_SRQMEM_SCRATCH_ERROR   0x133CUL   // Q9_u16: D1.w out (failure)
#endif
#ifndef Q9M_SRQMEM_SCRATCH_SUCCESS
#define Q9M_SRQMEM_SCRATCH_SUCCESS 0x1340UL   // Q9_u16: 0 = failure, 1 = success
#endif
#ifndef Q9M_SRTMEM_SCRATCH_ADDRIN
#define Q9M_SRTMEM_SCRATCH_ADDRIN  0x1344UL   // Q9_u32: A2 in (Q$SRtMem)
#endif
#ifndef Q9M_SRTMEM_SCRATCH_SIZEIN
#define Q9M_SRTMEM_SCRATCH_SIZEIN  0x1348UL   // Q9_u32: D0.l in
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSRqMemImpl / Q9M_SysSRtMemImpl
// Description:  Bridges from the assembler entries through the scratch cells.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSRqMemImpl(void)
{
    Q9_u32 sizeIn = Q9M_GetU32(Q9M_SRQMEM_SCRATCH_SIZEIN);
    Q9_u32 addr = 0, size = 0;
    Q9_u16 error = 0;

    if (Q9M_ProcSRqMem(sizeIn, &addr, &size, &error)) {
        Q9M_SetU32(Q9M_SRQMEM_SCRATCH_ADDR, addr);
        Q9M_SetU32(Q9M_SRQMEM_SCRATCH_SIZEOUT, size);
        Q9M_SetU16(Q9M_SRQMEM_SCRATCH_SUCCESS, 1);
    } else {
        Q9M_SetU16(Q9M_SRQMEM_SCRATCH_ERROR, error);
        Q9M_SetU16(Q9M_SRQMEM_SCRATCH_SUCCESS, 0);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSRqMemUntrack
// Description:  Takes the block just granted by Q9M_SysSRqMemImpl out of the owner table: the
//               caller was system code, the block belongs to the system (q9m68k_entry.a,
//               Q9M_SysFSRqMem / Q9M_SysFSRqCMem).
// Parameter:    none (block and size from the scratch cells)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSRqMemUntrack(void)
{
#if !defined(Q9M_TEST_HOST)
    Q9M_ProcMemTrackRemove(Q9M_GetU32(Q9M_SRQMEM_SCRATCH_ADDR),
                           Q9M_GetU32(Q9M_SRQMEM_SCRATCH_SIZEOUT));
#endif
}

void Q9M_SysSRtMemImpl(void)
{
    Q9_u32 addr = Q9M_GetU32(Q9M_SRTMEM_SCRATCH_ADDRIN);
    Q9_u32 size = Q9M_GetU32(Q9M_SRTMEM_SCRATCH_SIZEIN);

    Q9M_ProcSRtMem(addr, size);
}

// Scratch cells for Q$Trans (after the Q$Icpt block $1998..$19A0, q9m68k_procsleep.c).
#ifndef Q9M_TRANS_SCRATCH_SIZE
#define Q9M_TRANS_SCRATCH_SIZE 0x19A8UL // Q9_u32: D0.l in/out
#define Q9M_TRANS_SCRATCH_MODE 0x19ACUL // Q9_u32: D1.l in
#define Q9M_TRANS_SCRATCH_ADDR 0x19B0UL // Q9_u32: A0 in/out
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcTrans
// Description:  Q$Trans translates between the local CPU address of a block and its address on
//               another bus (dual-ported memory, e.g. for a DMA controller). The Q9 machine has
//               no second bus: both addresses are the same, so the translation is the identity
//               in both directions. A second bus would get its mapping here.
// Parameter:    Q9_u32 mode                      direction, 0 or 1
//               Q9_u32 *ioSize                   block size (unchanged)
//               Q9_u32 *ioAddr                   block address (unchanged)
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 for an unknown direction
//-------------------------------------------------------------------------------------------------
int Q9M_ProcTrans(Q9_u32 mode, Q9_u32 *ioSize, Q9_u32 *ioAddr, Q9_u16 *outError)
{
    *outError = 0;

    if (mode > 1UL) {
        *outError = 0x00D2U;   // bad parameter: unknown direction
        return 0;
    }

    (void)ioSize;
    (void)ioAddr;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysTransImpl
// Description:  Bridge for Q$Trans. The mode cell doubles as success flag on return.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysTransImpl(void)
{
    Q9_u32 size = Q9M_GetU32(Q9M_TRANS_SCRATCH_SIZE);
    Q9_u32 addr = Q9M_GetU32(Q9M_TRANS_SCRATCH_ADDR);
    Q9_u16 err = 0;

    if (Q9M_ProcTrans(Q9M_GetU32(Q9M_TRANS_SCRATCH_MODE), &size, &addr, &err)) {
        Q9M_SetU32(Q9M_TRANS_SCRATCH_SIZE, size);
        Q9M_SetU32(Q9M_TRANS_SCRATCH_ADDR, addr);
        Q9M_SetU32(Q9M_TRANS_SCRATCH_MODE, 1UL);   // success
    } else {
        Q9M_SetU32(Q9M_TRANS_SCRATCH_SIZE, (Q9_u32)err);
        Q9M_SetU32(Q9M_TRANS_SCRATCH_MODE, 0UL);
    }
}
