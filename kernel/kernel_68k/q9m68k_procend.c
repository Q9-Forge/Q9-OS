//-------------------------------------------------------------------------------------------------
// File:         q9m68k_procend.c
//
// Description:  End of a process: Q$Exit (callcode $06), Q$Wait (callcode $04) and Q$DExit
//               (release of a debugged child).
// Owner:        cla / afoe
// Version:      0.13
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-27| 0.11| Descriptor size from q9m68k_config.h                                     | cla
// 26-11-27| 0.12| Development kernel: system stack guard checked when the slot is freed    | cla
// 26-11-28| 0.13| Descriptor size at run time (D_ProcSz)                                   | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Q$Exit    in:  D1.w = status for the parent;  never returns.
//           Unlinks the primary module and the trap modules, closes the paths, returns the
//           memory, frees dead children. If the parent already waits, it is woken with the
//           child's id and status and the descriptor is freed; otherwise the process stays a
//           zombie until the parent calls Q$Wait.
// Q$Wait    out: D0.w = id of the ended child, D1.w = its status
//           error: carry set, D1.w = $E2 (no children)
//           Blocks until one child ends; a child that ended earlier is collected at once. With
//           several children, every Q$Wait collects one.
//
// Not done: freeing the descriptor at once when the parent is already dead (the parent is
// assumed alive). A free slot's state byte is not reliable, because the free list link uses
// offset 0; a "dead parent" test would need a separate "in use" field.
//
// Children are found by a scan over the whole process pool (a few dozen slots) instead of a
// sibling list. This works because the pool is cleared before its free list is built
// (q9m68k_tables.c) and Q9M_ProcPoolFree clears the parent field: a free slot always has
// parent 0, and a searched descriptor is never 0.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

extern void   Q9M_SchedInsert(Q9_u32 desc);        // q9m68k_sched.c
extern Q9_u32 Q9M_SchedFirstPick(void);             // q9m68k_sched.c: next process, no current one
extern void   Q9M_WaitQRemove(Q9_u32 desc);         // q9m68k_sched.c
extern int    Q9M_IcptDeliver(Q9_u32 desc, Q9_u16 signal);  // q9m68k_icpt.c
extern Q9_u32 Q9M_ModDirUnlinkByHeader(Q9_u32 hdrAddr); // q9m68k_moddir.c
extern void   Q9M_FreeMem(Q9_u32 addr, Q9_u32 size); // q9m68k_arena.c
extern void   Q9M_ProcMemReleaseAll(Q9_u32 owner);   // q9m68k_sysmem.c
extern void   Q9M_AlarmCleanupProcess(Q9_u32 desc);  // q9m68k_alarm.c
#if defined(Q9M_MEMTRACE_ARENA)
extern void   Q9M_MemTraceEmit(Q9_u32 operation, Q9_u32 requested, Q9_u32 address, Q9_u32 size,
                               Q9_u32 error, Q9_u32 freeHead);   // q9m68k_debug.c
#endif
#if defined(Q9M_MEMTRACE_ARENA)
extern void   Q9M_MemTraceSetModule(Q9_u32 header); // q9m68k_debug.c
extern void   Q9M_MemTraceClearModule(void);        // q9m68k_debug.c
extern void   Q9M_MemTraceEmit(Q9_u32 operation,
                               Q9_u32 requested,
                               Q9_u32 address,
                               Q9_u32 size,
                               Q9_u32 error,
                               Q9_u32 freeHead);
#define Q9M_MEMTRACE_OP_PROC_RELEASE 6UL
#define Q9M_MEMTRACE_OP_RESOURCES    8UL
#define Q9M_D_FREEMEM 0x0404UL
extern void   Q9M_ModDirResTotals(Q9_u32 *outLinks, Q9_u32 *outEntries); // q9m68k_moddir.c
#endif

// Descriptor fields (full layout: q9m68k_firstproc.c); a host test may override them.
#ifndef Q9M_PROCDESC_STATE_OFF
#define Q9M_PROCDESC_STATE_OFF      0x1DUL
#endif
#ifndef Q9M_PROCDESC_PARENT_OFF
#define Q9M_PROCDESC_PARENT_OFF     0x1B8UL
#endif
#ifndef Q9M_PROCDESC_MODHDR_OFF
#define Q9M_PROCDESC_MODHDR_OFF     0x38UL
#endif
#ifndef Q9M_PROCDESC_EXITSTATUS_OFF
#define Q9M_PROCDESC_EXITSTATUS_OFF 0x1C0UL
#endif
#ifndef Q9M_PROCDESC_SAVEDSP_OFF
#define Q9M_PROCDESC_SAVEDSP_OFF    0x08UL
#endif
#ifndef Q9M_PROCDESC_ALLOCBASE_OFF
#define Q9M_PROCDESC_ALLOCBASE_OFF  0x1B0UL
#endif
#ifndef Q9M_PROCDESC_ALLOCSIZE_OFF
#define Q9M_PROCDESC_ALLOCSIZE_OFF  0x1B4UL
#endif
#ifndef Q9M_PROCDESC_TRAPTBL_OFF
#define Q9M_PROCDESC_TRAPTBL_OFF    0x2D8UL
#endif
#ifndef Q9M_PROCDESC_PATH_OFF
#define Q9M_PROCDESC_PATH_OFF       0x168UL
#endif
#ifndef Q9M_PROCDESC_PATH_COUNT
#define Q9M_PROCDESC_PATH_COUNT     32UL
#endif

#define Q9M_TRAPTBL_ENTRY_SIZE      12UL
#define Q9M_TRAPTBL_ENTRIES         15UL
#define Q9M_TRAPTBL_OFF_MODPTR      0UL
#define Q9M_TRAPTBL_OFF_EXECENTRY   4UL
#define Q9M_TRAPTBL_OFF_STATICPTR   8UL
#define Q9M_TRAPTBL_SIZE_BASE       0x38CUL
// Extra reference counters for manager paths copied by Q$Fork (64 bytes, index = path number
// & $3F): how many process path table entries exist beyond the manager's own count. A close
// with a counter > 0 only counts down (Q9M_TrapTryManagerPathIO), and so does process exit.
#ifndef Q9M_MGRREF_ADDR
#define Q9M_MGRREF_ADDR 0x2500UL
#endif

#ifndef Q9M_PATHPOOL_BASE_ADDR             // a host test may override it
#define Q9M_PATHPOOL_BASE_ADDR      0x1214UL
#endif
#ifndef Q9M_PATHPOOL_FREE_ADDR
#define Q9M_PATHPOOL_FREE_ADDR      0x121CUL
#endif
#define Q9M_PATHDESC_SIZE           256UL
#define Q9M_PATHDESC_REF_OFF        0x04UL

#define Q9M_PROCDESC_STATE_ACTIVE  'a'
#define Q9M_PROCDESC_STATE_ZOMBIE  'z'
#define Q9M_PROCDESC_STATE_WAITING 'w'
#ifndef Q9M_PROCDESC_DBGPAR_OFF
#define Q9M_PROCDESC_DBGPAR_OFF    0x2C4UL    // debugger of this process (same as q9m68k_firstproc.c)
#endif
#ifndef Q9M_PROCDESC_DBGINSTR_OFF
#define Q9M_PROCDESC_DBGINSTR_OFF  0x2C8UL
#endif
#ifndef Q9M_PROCDESC_DBGTOTAL_OFF
#define Q9M_PROCDESC_DBGTOTAL_OFF  0x2CCUL
#endif
#ifndef Q9M_PROCDESC_DBGREG_OFF
#define Q9M_PROCDESC_DBGREG_OFF    0x2C0UL
#endif
#define Q9M_E_PRCABT               0x00E4U    // process aborted: a debugged child called Q$Exit

// Q9M_PROCDESC_SIZE: q9m68k_config.h
#ifndef Q9M_PROCPOOL_BASE_ADDR
#define Q9M_PROCPOOL_BASE_ADDR 0x1204UL
#endif
#ifndef Q9M_PROCPOOL_FREE_ADDR
#define Q9M_PROCPOOL_FREE_ADDR 0x120CUL
#endif
#ifndef Q9M_PROCPOOL_COUNT_ADDR
#define Q9M_PROCPOOL_COUNT_ADDR 0x1220UL
#endif

// System globals: current process descriptor (a literal address, no linked symbol).
#ifndef Q9_D_PROC
#define Q9_D_PROC 0x04CUL
#endif

#define Q9M_E_NOCHLD 0x00E2U   // no children

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
static Q9_u16 Q9M_GetU16(Q9_u32 addr) { return *(volatile Q9_u16 *)addr; }
static void   Q9M_SetU16(Q9_u32 addr, Q9_u16 value) { *(volatile Q9_u16 *)addr = value; }
static Q9_u8  Q9M_GetU8(Q9_u32 addr) { return *(volatile Q9_u8 *)addr; }
static void   Q9M_SetU8(Q9_u32 addr, Q9_u8 value) { *(volatile Q9_u8 *)addr = value; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcReleasePaths
// Description:  Clears every path of an ending process, including the standard paths 0..2
//               (inherited paths are counted like duplicates). Placeholders (< 3) are only
//               cleared. A manager path (bit 15) is no index into the kernel path pool: only
//               its extra reference counter is counted down. A kernel path descriptor returns to
//               the pool when its last reference goes.
// Parameter:    Q9_u32 desc                      process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ProcReleasePaths(Q9_u32 desc)
{
    Q9_u32 i;

    for (i = 0; i < Q9M_PROCDESC_PATH_COUNT; ++i) {
        Q9_u16 pathNum = Q9M_GetU16(desc + Q9M_PROCDESC_PATH_OFF + i * 2UL);
        Q9_u32 pathDesc;
        Q9_u16 refs;

        if (pathNum == 0)
            continue;
        Q9M_SetU16(desc + Q9M_PROCDESC_PATH_OFF + i * 2UL, 0);
        if (pathNum < 3)
            continue;
        if (pathNum & 0x8000U) {
            Q9_u32 cell = Q9M_MGRREF_ADDR + (Q9_u32)(pathNum & 0x3FU);
            Q9_u8 r = Q9M_GetU8(cell);
            if (r > 0)
                Q9M_SetU8(cell, (Q9_u8)(r - 1));
            continue;
        }

        pathDesc = Q9M_GetU32(Q9M_PATHPOOL_BASE_ADDR) +
                   ((Q9_u32)pathNum - 3UL) * Q9M_PATHDESC_SIZE;
        refs = Q9M_GetU16(pathDesc + Q9M_PATHDESC_REF_OFF);
        if (refs > 0)
            --refs;
        Q9M_SetU16(pathDesc + Q9M_PATHDESC_REF_OFF, refs);
        if (refs == 0) {
            Q9M_SetU32(pathDesc, Q9M_GetU32(Q9M_PATHPOOL_FREE_ADDR));
            Q9M_SetU32(Q9M_PATHPOOL_FREE_ADDR, pathDesc);
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcReleaseTrapLinks
// Description:  Drops the module references of the trap table and clears it. The static blocks
//               belong to the memory owner table and are returned by Q9M_ProcReleaseMemory.
//               Repeating the call is harmless.
// Parameter:    Q9_u32 desc                      process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ProcReleaseTrapLinks(Q9_u32 desc)
{
    Q9_u32 i;

    for (i = 0; i < Q9M_TRAPTBL_ENTRIES; ++i) {
        Q9_u32 slot = desc + Q9M_PROCDESC_TRAPTBL_OFF +
                      i * Q9M_TRAPTBL_ENTRY_SIZE;
        Q9_u32 mod = Q9M_GetU32(slot + Q9M_TRAPTBL_OFF_MODPTR);

        if (mod != 0)
            Q9M_ModDirUnlinkByHeader(mod);
        Q9M_SetU32(slot + Q9M_TRAPTBL_OFF_MODPTR, 0);
        Q9M_SetU32(slot + Q9M_TRAPTBL_OFF_EXECENTRY, 0);
        Q9M_SetU32(slot + Q9M_TRAPTBL_OFF_STATICPTR, 0);
        Q9M_SetU32(desc + Q9M_TRAPTBL_SIZE_BASE + i * 4UL, 0);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SetFrameReg
// Description:  Writes one register of the 60-byte register save area byte by byte (0..7 =
//               D0..D7, 8..14 = A0..A6); local copy of the function in q9m68k_firstproc.c.
// Parameter:    Q9_u32 frameBase                 start of the register save area
//               Q9_u32 regIndex                  register index
//               Q9_u32 value                     value
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_SetFrameReg(Q9_u32 frameBase, Q9_u32 regIndex, Q9_u32 value)
{
    Q9_u32 addr = frameBase + regIndex * 4UL;

    Q9M_SetU8(addr + 0, (Q9_u8)(value >> 24));
    Q9M_SetU8(addr + 1, (Q9_u8)(value >> 16));
    Q9M_SetU8(addr + 2, (Q9_u8)(value >> 8));
    Q9M_SetU8(addr + 3, (Q9_u8)value);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcReleaseMemory
// Description:  Returns the process block exactly once (the fields are cleared before the
//               arena call, so a second call does nothing) and all blocks of the memory owner
//               table.
// Parameter:    Q9_u32 desc                      process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ProcReleaseMemory(Q9_u32 desc)
{
    Q9_u32 base = Q9M_GetU32(desc + Q9M_PROCDESC_ALLOCBASE_OFF);
    Q9_u32 size = Q9M_GetU32(desc + Q9M_PROCDESC_ALLOCSIZE_OFF);
#if defined(Q9M_MEMTRACE_ARENA)
    Q9_u32 header = Q9M_GetU32(desc + Q9M_PROCDESC_MODHDR_OFF);
#endif

    Q9M_SetU32(desc + Q9M_PROCDESC_ALLOCBASE_OFF, 0);
    Q9M_SetU32(desc + Q9M_PROCDESC_ALLOCSIZE_OFF, 0);

    if (base != 0 && size != 0) {
        // Keep the ending module as trace context (the current process cell may be cleared
        // already); requested = descriptor and error = module header mark this event.
#if defined(Q9M_MEMTRACE_ARENA)
        Q9M_MemTraceSetModule(header);
        Q9M_MemTraceEmit(Q9M_MEMTRACE_OP_PROC_RELEASE, desc, base, size,
                         header, Q9M_GetU32(Q9M_D_FREEMEM));
#endif
        Q9M_FreeMem(base, size);
#if defined(Q9M_MEMTRACE_ARENA)
        Q9M_MemTraceClearModule();
#endif
    }

    Q9M_ProcMemReleaseAll(desc);
}

#if defined(Q9M_MEMTRACE_ARENA)
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcResAudit
// Description:  Resource balance at process end: line "M R r=<sum of link counts>
//               a=<module directory entries> s=<used trap slots of all processes>". Between two
//               marks all three values must stay the same (leak test).
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ProcResAudit(void)
{
    Q9_u32 base  = Q9M_GetU32(Q9M_PROCPOOL_BASE_ADDR);
    Q9_u32 count = Q9M_GetU32(Q9M_PROCPOOL_COUNT_ADDR);
    Q9_u32 links = 0, entries = 0, trapSlots = 0, i, k;

    Q9M_ModDirResTotals(&links, &entries);
    for (i = 0; i < count; i++) {
        Q9_u32 desc = base + i * Q9M_PROCDESC_SIZE;

        for (k = 0; k < Q9M_TRAPTBL_ENTRIES; k++)
            if (Q9M_GetU32(desc + Q9M_PROCDESC_TRAPTBL_OFF + k * Q9M_TRAPTBL_ENTRY_SIZE + Q9M_TRAPTBL_OFF_MODPTR) != 0)
                trapSlots++;
    }
    Q9M_MemTraceEmit(Q9M_MEMTRACE_OP_RESOURCES, links, entries, trapSlots, 0UL, 0UL);
}
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcPoolFree
// Description:  Returns a descriptor slot to the free list (counterpart of Q9M_ProcPoolAlloc in
//               q9m68k_firstproc.c). Releases alarms, trap links, paths and memory, then clears
//               parent, module, status and debugger fields before the free list link overwrites
//               offset 0 (a free slot always has parent 0).
// Parameter:    Q9_u32 desc                      process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ProcPoolFree(Q9_u32 desc)
{
#if defined(Q9M_MEMTRACE_ARENA) && Q9M_PROCDESC_HAS_SYSSTK
    // Development kernel: the guard at the bottom of the system stack must have survived the
    // process; otherwise its services ran over the stack into the descriptor fields. Stop with
    // a trace line (operation $30, address = descriptor, size = the guard found), as the
    // free list check of q9m68k_arena.c does.
    if (Q9M_GetU32(desc + Q9M_PROCDESC_SYSSTK_OFF) != Q9M_SYSSTK_GUARD) {
        Q9M_MemTraceEmit(0x30UL, 0UL, desc, Q9M_GetU32(desc + Q9M_PROCDESC_SYSSTK_OFF), 0UL, 0UL);
        for (;;)
            ;
    }
#endif
    Q9M_AlarmCleanupProcess(desc);
    Q9M_ProcReleaseTrapLinks(desc);
    Q9M_ProcReleasePaths(desc);
    Q9M_ProcReleaseMemory(desc);
    Q9M_SetU32(desc + Q9M_PROCDESC_PARENT_OFF, 0);
    Q9M_SetU32(desc + Q9M_PROCDESC_MODHDR_OFF, 0);
    Q9M_SetU16(desc + Q9M_PROCDESC_EXITSTATUS_OFF, 0);
    Q9M_SetU32(desc + Q9M_PROCDESC_DBGPAR_OFF, 0);      // a later process in this slot is no debug child
    Q9M_SetU32(desc + Q9M_PROCDESC_DBGINSTR_OFF, 0);
    Q9M_SetU32(desc + Q9M_PROCDESC_DBGTOTAL_OFF, 0);

    Q9M_SetU32(desc, Q9M_GetU32(Q9M_PROCPOOL_FREE_ADDR));
    Q9M_SetU32(Q9M_PROCPOOL_FREE_ADDR, desc);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcExitFreeDeadChildren
// Description:  Frees the zombie children of an ending process at once: nobody can wait for
//               them any more.
// Parameter:    Q9_u32 callerDesc                ending process
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ProcExitFreeDeadChildren(Q9_u32 callerDesc)
{
    Q9_u32 base  = Q9M_GetU32(Q9M_PROCPOOL_BASE_ADDR);
    Q9_u32 count = Q9M_GetU32(Q9M_PROCPOOL_COUNT_ADDR);
    Q9_u32 i;

    for (i = 0; i < count; i++) {
        Q9_u32 slot = base + i * Q9M_PROCDESC_SIZE;

        if (Q9M_GetU32(slot + Q9M_PROCDESC_PARENT_OFF) == callerDesc
            && Q9M_GetU8(slot + Q9M_PROCDESC_STATE_OFF) == Q9M_PROCDESC_STATE_ZOMBIE)
            Q9M_ProcPoolFree(slot);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcDebugChildExit
// Description:  Q$Exit of a child created by Q$DFork. Its resources are not released: the child
//               stays stopped (state 'w') until the debugger calls Q$DExit. A waiting debugger
//               continues with carry set, D1.w = $E4 and D0.l = instructions executed.
// Parameter:    Q9_u32 child                     ending child
//               Q9_u32 owner                     its debugger
//               Q9_u16 exitStatus                exit status
// Return:       Q9_u32                           next process to run (0 = none)
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_ProcDebugChildExit(Q9_u32 child, Q9_u32 owner, Q9_u16 exitStatus)
{
    Q9_u32 ownerSP = Q9M_GetU32(owner + Q9M_PROCDESC_SAVEDSP_OFF);

    Q9M_SetU16(child + Q9M_PROCDESC_EXITSTATUS_OFF, exitStatus);
    Q9M_SetU8(child + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_WAITING);
    Q9M_SetU32(child + Q9M_PROCDESC_DBGINSTR_OFF, 0);
    if (owner == 0 || Q9M_GetU8(owner + Q9M_PROCDESC_STATE_OFF) != Q9M_PROCDESC_STATE_WAITING)
        return Q9M_SchedFirstPick();            // no waiting debugger: the child just stays stopped

    Q9M_SetFrameReg(ownerSP, 0UL, Q9M_GetU32(child + Q9M_PROCDESC_DBGTOTAL_OFF));   // d0.l executed
    Q9M_SetFrameReg(ownerSP, 1UL, (Q9_u32)Q9M_E_PRCABT);                            // d1.w error
    Q9M_SetFrameReg(ownerSP, 2UL, 0UL);
    Q9M_SetU16(ownerSP + 60UL, (Q9_u16)(Q9M_GetU16(ownerSP + 60UL) | 1U));          // carry in the saved SR
    Q9M_WaitQRemove(owner);
    Q9M_SetU8(owner + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ACTIVE);
    Q9M_SchedInsert(owner);
    return Q9M_SchedFirstPick();
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcExit
// Description:  Q$Exit (see the file header). The process block is freed while the kernel
//               still runs on the stack at its upper end; this is safe because the arena only
//               writes the start of the block and no allocation follows before the switch. A
//               waiting parent gets the child's id and status written into D0/D1 of its saved
//               frame, so it wakes up with the normal Q$Wait result.
// Parameter:    Q9_u32 callerDesc                ending process
//               Q9_u16 exitStatus                status for the parent
// Return:       Q9_u32                           next process to run, 0 if none is ready
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcExit(Q9_u32 callerDesc, Q9_u16 exitStatus)
{
    Q9_u32 modHdr     = Q9M_GetU32(callerDesc + Q9M_PROCDESC_MODHDR_OFF);
    Q9_u32 parentDesc = Q9M_GetU32(callerDesc + Q9M_PROCDESC_PARENT_OFF);

    if (Q9M_GetU32(callerDesc + Q9M_PROCDESC_DBGPAR_OFF) != 0)
        return Q9M_ProcDebugChildExit(callerDesc, Q9M_GetU32(callerDesc + Q9M_PROCDESC_DBGPAR_OFF), exitStatus);

    if (modHdr != 0) {
        Q9M_ModDirUnlinkByHeader(modHdr);
        Q9M_SetU32(callerDesc + Q9M_PROCDESC_MODHDR_OFF, 0);
    }

    Q9M_ProcReleaseTrapLinks(callerDesc);
    Q9M_ProcReleasePaths(callerDesc);

    Q9M_ProcReleaseMemory(callerDesc);

    Q9M_ProcExitFreeDeadChildren(callerDesc);

    if (parentDesc != 0 && Q9M_GetU8(parentDesc + Q9M_PROCDESC_STATE_OFF) == Q9M_PROCDESC_STATE_WAITING) {
        // Parent waits already: wake it with the result, free the child at once.
        Q9_u32 childPid = (callerDesc - Q9M_GetU32(Q9M_PROCPOOL_BASE_ADDR)) / Q9M_PROCDESC_SIZE + 1;
        Q9_u32 parentSP = Q9M_GetU32(parentDesc + Q9M_PROCDESC_SAVEDSP_OFF);

        Q9M_WaitQRemove(parentDesc);
        Q9M_SetFrameReg(parentSP, 0, childPid);
        Q9M_SetFrameReg(parentSP, 1, (Q9_u32)exitStatus);
        Q9M_SetU8(parentDesc + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ACTIVE);
        Q9M_SchedInsert(parentDesc);

        Q9M_ProcPoolFree(callerDesc);
    } else {
        // Parent has not called Q$Wait yet: zombie until a later Q$Wait finds it.
        Q9M_SetU8(callerDesc + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ZOMBIE);
        Q9M_SetU16(callerDesc + Q9M_PROCDESC_EXITSTATUS_OFF, exitStatus);
    }

    // The caller never continues: forced switch without a current process to queue again.
#if defined(Q9M_MEMTRACE_ARENA)
    Q9M_ProcResAudit();
#endif
    return Q9M_SchedFirstPick();
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcWaitTryReap
// Description:  One attempt of Q$Wait: searches the pool for a child of the caller.
// Parameter:    Q9_u32 callerDesc                waiting process
//               Q9_u32 *outChildPid              receives the child's id (zombie found)
//               Q9_u16 *outExitStatus            receives its status
//               Q9_u16 *outError                 receives $E2 if there is no child at all;
//                                                unchanged if a child is still alive
// Return:       int                              1 = a zombie was collected and freed;
//                                                0 = no child (error set) or must block
//-------------------------------------------------------------------------------------------------
int Q9M_ProcWaitTryReap(Q9_u32 callerDesc, Q9_u32 *outChildPid, Q9_u16 *outExitStatus, Q9_u16 *outError)
{
    Q9_u32 base  = Q9M_GetU32(Q9M_PROCPOOL_BASE_ADDR);
    Q9_u32 count = Q9M_GetU32(Q9M_PROCPOOL_COUNT_ADDR);
    Q9_u32 i;
    int hasAnyChild = 0;

    for (i = 0; i < count; i++) {
        Q9_u32 slot = base + i * Q9M_PROCDESC_SIZE;

        if (Q9M_GetU32(slot + Q9M_PROCDESC_PARENT_OFF) != callerDesc)
            continue;

        hasAnyChild = 1;

        if (Q9M_GetU8(slot + Q9M_PROCDESC_STATE_OFF) == Q9M_PROCDESC_STATE_ZOMBIE) {
            *outChildPid   = (slot - base) / Q9M_PROCDESC_SIZE + 1;
            *outExitStatus = Q9M_GetU16(slot + Q9M_PROCDESC_EXITSTATUS_OFF);
            Q9M_ProcPoolFree(slot);
            return 1;
        }
    }

    if (!hasAnyChild)
        *outError = (Q9_u16)Q9M_E_NOCHLD;

    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcDebugExit
// Description:  Q$DExit: releases a child created by Q$DFork without making it a zombie. Only
//               its own debugger may do so. The primary module link is dropped here as well
//               (Q9M_ProcPoolFree does not do it).
// Parameter:    Q9_u16 childPid                  child's process id
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcDebugExit(Q9_u16 childPid, Q9_u16 *outError)
{
    Q9_u32 base = Q9M_GetU32(Q9M_PROCPOOL_BASE_ADDR);
    Q9_u32 count = Q9M_GetU32(Q9M_PROCPOOL_COUNT_ADDR);
    Q9_u32 desc;
    Q9_u32 owner;

    *outError = 0;
    if (childPid == 0 || (Q9_u32)childPid > count) {
        *outError = 0x00E0U;
        return 0;
    }
    desc = base + ((Q9_u32)childPid - 1UL) * Q9M_PROCDESC_SIZE;
    if (Q9M_GetU8(desc + Q9M_PROCDESC_STATE_OFF) != Q9M_PROCDESC_STATE_WAITING) {
        *outError = 0x00E0U;
        return 0;
    }
    owner = Q9M_GetU32(desc + Q9M_PROCDESC_DBGPAR_OFF);
    if (owner == 0 || owner != Q9M_GetU32(Q9_D_PROC)) {
        *outError = 0x00E0U;
        return 0;
    }
    {
        Q9_u32 modHdr = Q9M_GetU32(desc + Q9M_PROCDESC_MODHDR_OFF);
        if (modHdr != 0) {
            Q9M_ModDirUnlinkByHeader(modHdr);
            Q9M_SetU32(desc + Q9M_PROCDESC_MODHDR_OFF, 0);
        }
    }
    Q9M_ProcPoolFree(desc);
    return 1;
}

// Scratch cells for Q9M_SysFExit/Q9M_SysFWait (after the wait queue sentinel $12A0 and its
// $38 bytes, q9m68k_sched.c).
#ifndef Q9M_WAIT_SCRATCH_CHILDPID
#define Q9M_WAIT_SCRATCH_CHILDPID   0x12D8UL   // Q9_u16: D0.w out (success)
#endif
#ifndef Q9M_WAIT_SCRATCH_EXITSTATUS
#define Q9M_WAIT_SCRATCH_EXITSTATUS 0x12DCUL   // Q9_u16: D1.w out (success)
#endif
#ifndef Q9M_WAIT_SCRATCH_ERRORCODE
#define Q9M_WAIT_SCRATCH_ERRORCODE  0x12E0UL   // Q9_u16: D1.w out (no children)
#endif
#ifndef Q9M_WAIT_SCRATCH_OUTCOME
#define Q9M_WAIT_SCRATCH_OUTCOME    0x12E4UL   // Q9_u16: 0 block, 1 done, 2 no children, 3 deliver signal
#endif
#ifndef Q9M_EXIT_SCRATCH_STATUS
#define Q9M_EXIT_SCRATCH_STATUS     0x12E8UL   // Q9_u16: D1.w in
#endif
#ifndef Q9M_EXIT_SCRATCH_NEXT
#define Q9M_EXIT_SCRATCH_NEXT       0x12ECUL   // Q9_u32: next descriptor out
#endif
#define Q9M_DEXIT_SCRATCH_PID       0x1EECUL
#define Q9M_DEXIT_SCRATCH_ERROR     0x1EF0UL
#define Q9M_DEXIT_SCRATCH_SUCCESS   0x1EF4UL

#ifndef Q9M_WAIT_SIGNAL_OFF
#define Q9M_WAIT_SIGNAL_OFF  0x26UL    // pending signal (word)
#endif
#ifndef Q9M_WAIT_SIGLVL_OFF
#define Q9M_WAIT_SIGLVL_OFF  0x210UL   // signal mask level (byte)
#endif
#ifndef Q9M_WAIT_SIGVEC_OFF
#define Q9M_WAIT_SIGVEC_OFF  0x28UL    // intercept routine (0 = none)
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_WaitSignalPending
// Description:  Clears the signal mask (Q$Wait does that) and tells whether a signal is pending.
// Parameter:    Q9_u32 desc                      process descriptor
// Return:       int                              1 if a signal is pending, else 0
//-------------------------------------------------------------------------------------------------
static int Q9M_WaitSignalPending(Q9_u32 desc)
{
    volatile Q9_u8 *d = (volatile Q9_u8 *)desc;
    if (desc == 0)
        return 0;
    d[Q9M_WAIT_SIGLVL_OFF] = 0;
    return (d[Q9M_WAIT_SIGNAL_OFF] | d[Q9M_WAIT_SIGNAL_OFF + 1]) != 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysWaitImpl
// Description:  Bridge for Q$Wait (no input registers). Outcome for the assembler side:
//               1 = done (a zombie was collected, or a signal is pending and the process has no
//               intercept routine: child id 0); 2 = no children; 3 = a signal is pending and
//               must be delivered to the intercept routine first (Q9M_SysFWait_Signal);
//               0 = block.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysWaitImpl(void)
{
    Q9_u32 callerDesc = Q9M_GetU32(Q9_D_PROC);
    Q9_u32 childPid = 0;
    Q9_u16 exitStatus = 0;
    Q9_u16 error = 0;

    if (Q9M_ProcWaitTryReap(callerDesc, &childPid, &exitStatus, &error)) {
        Q9M_SetU16(Q9M_WAIT_SCRATCH_CHILDPID, (Q9_u16)childPid);
        Q9M_SetU16(Q9M_WAIT_SCRATCH_EXITSTATUS, exitStatus);
        Q9M_SetU16(Q9M_WAIT_SCRATCH_OUTCOME, 1);
    } else if (error != 0) {
        Q9M_SetU16(Q9M_WAIT_SCRATCH_ERRORCODE, error);
        Q9M_SetU16(Q9M_WAIT_SCRATCH_OUTCOME, 2);
    } else if (Q9M_WaitSignalPending(callerDesc)) {
        if (Q9M_GetU32(callerDesc + Q9M_WAIT_SIGVEC_OFF) != 0UL) {
            Q9M_SetU16(Q9M_WAIT_SCRATCH_OUTCOME, 3);
        } else {
            Q9M_SetU16(Q9M_WAIT_SCRATCH_CHILDPID, 0);
            Q9M_SetU16(Q9M_WAIT_SCRATCH_EXITSTATUS, 0);
            Q9M_SetU16(Q9M_WAIT_SCRATCH_OUTCOME, 1);
        }
    } else {
        Q9M_SetU16(Q9M_WAIT_SCRATCH_OUTCOME, 0);   // the assembler side must block
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcWaitDeliver
// Description:  Called by Q9M_SysFWait_Signal after the caller's registers and stack pointer
//               are saved and room is kept free below (Q9M_IcptFrameGap, as for Q$Sleep):
//               queues the caller again and delivers the pending signal (the intercept frame is
//               built below the saved SP).
// Parameter:    none
// Return:       Q9_u32                           next process to run (0 = none), in D0
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcWaitDeliver(void)
{
    Q9_u32 desc = Q9M_GetU32(Q9_D_PROC);
    Q9_u16 pending = Q9M_GetU16(desc + Q9M_WAIT_SIGNAL_OFF);

    Q9M_SchedInsert(desc);
    if (pending != 0U)
        (void)Q9M_IcptDeliver(desc, pending);
    return Q9M_SchedFirstPick();
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysExitImpl / Q9M_SysDExitImpl
// Description:  Bridges for Q$Exit and Q$DExit.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysExitImpl(void)
{
    Q9_u32 callerDesc = Q9M_GetU32(Q9_D_PROC);
    Q9_u16 exitStatus = Q9M_GetU16(Q9M_EXIT_SCRATCH_STATUS);
    Q9_u32 next = Q9M_ProcExit(callerDesc, exitStatus);

    Q9M_SetU32(Q9M_EXIT_SCRATCH_NEXT, next);
}

void Q9M_SysDExitImpl(void)
{
    Q9_u16 error = 0;
    int ok = Q9M_ProcDebugExit(Q9M_GetU16(Q9M_DEXIT_SCRATCH_PID), &error);

    Q9M_SetU16(Q9M_DEXIT_SCRATCH_ERROR, error);
    Q9M_SetU16(Q9M_DEXIT_SCRATCH_SUCCESS, (Q9_u16)(ok ? 1 : 0));
}
