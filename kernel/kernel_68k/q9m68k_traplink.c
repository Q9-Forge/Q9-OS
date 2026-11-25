//-------------------------------------------------------------------------------------------------
// File:         q9m68k_traplink.c
//
// Description:  Q$TLink (callcode $21): installs a user trap handler module for the current
//               process (for example the C library, which a C program installs on trap 13).
//               This file keeps the books: link the module, get its static storage, apply its
//               initialized data, enter it in the trap table of the process. The call of the
//               module's init routine (once, with its own stack frame) is done by Q9M_SysFTLink
//               (q9m68k_entry.a).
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
// Q$TLink   in:  D0.w = trap number (1..15), D1.l = additional static memory,
//                A0 = module name (0 or empty: remove the handler and free its storage)
//           out: A0 = behind the name, A1 = trap entry (exec entry of the module),
//                A2 = module; error: carry set, D1.w = error number
//
// - Trap table of the process: a kernel field of the descriptor at $2D8, 15 entries of 12 bytes
//   (+0 module, 0 = free; +4 exec entry; +8 static storage), followed at $38C by 15 sizes of
//   4 bytes. Only the kernel's own trap dispatcher (q9m68k_exctable.c) reads it.
// - A module that is not in the module directory is not loaded from disk (link only).
// - A trap that is already in use gives $D1 (module busy).

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

extern Q9_u32 Q9M_ModDirLinkByName(Q9_u16 desiredTyLang, const char *name);   // q9m68k_moddir.c
extern Q9_u32 Q9M_ModDirUnlinkByHeader(Q9_u32 hdrAddr);                       // q9m68k_moddir.c
extern int    Q9M_ProcSRqMem(Q9_u32 requestedSize, Q9_u32 *outAddr, Q9_u32 *outSize, Q9_u16 *outError);
extern void   Q9M_ProcSRtMem(Q9_u32 addr, Q9_u32 size);                       // q9m68k_sysmem.c
#if defined(Q9M_MEMTRACE_ARENA)
extern void   Q9M_MemTraceSetModule(Q9_u32 header);
extern void   Q9M_MemTraceClearModule(void);
#endif

// Module header offsets.
#define Q9M_MH_EXEC   0x30UL
#define Q9M_MH_MEM    0x38UL
#define Q9M_MH_INIT   0x48UL
#define Q9M_MH_IDATA  0x40UL   // initialized data
#define Q9M_MH_IREFS  0x44UL   // relocation tables

#ifndef Q9_D_PROC
#define Q9_D_PROC 0x04CUL
#endif

// Trap table of the process (see the file header). It does not overlap the intercept depth
// ($1CC), the event fields ($1D0/$1D4), the signal mask ($210) or the debugger fields
// ($2C0..$2D7).
#ifndef Q9M_PROCDESC_TRAPTBL_OFF
#define Q9M_PROCDESC_TRAPTBL_OFF 0x2D8UL
#endif
#define Q9M_TRAPTBL_ENTRY_SIZE   12UL
#define Q9M_TRAPTBL_OFF_MODPTR    0UL
#define Q9M_TRAPTBL_OFF_EXECENTRY 4UL
#define Q9M_TRAPTBL_OFF_STATICPTR 8UL
#define Q9M_TRAPTBL_SIZE_BASE      0x38CUL

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
static Q9_u8  Q9M_GetU8(Q9_u32 addr) { return *(volatile Q9_u8 *)addr; }
static void   Q9M_SetU8(Q9_u32 addr, Q9_u8 value) { *(volatile Q9_u8 *)addr = value; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_TLinkReadU32BE / Q9M_TLinkReadU16BE
// Description:  Read a big-endian long or word from module data byte by byte.
// Parameter:    Q9_u32 addr                      address
// Return:       Q9_u32 / Q9_u16                  value
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_TLinkReadU32BE(Q9_u32 addr)
{
    const volatile Q9_u8 *p = (const volatile Q9_u8 *)addr;
    return ((Q9_u32)p[0] << 24) | ((Q9_u32)p[1] << 16) |
           ((Q9_u32)p[2] << 8)  | (Q9_u32)p[3];
}

static Q9_u16 Q9M_TLinkReadU16BE(Q9_u32 addr)
{
    const volatile Q9_u8 *p = (const volatile Q9_u8 *)addr;
    return (Q9_u16)(((Q9_u32)p[0] << 8) | (Q9_u32)p[1]);
}

#define Q9M_ERR_BMID 0x00CDU   // bad module header

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ApplyInitializedData
// Description:  Copies the initialized data of a module into a data block and relocates its
//               pointers. Same rules as the function of the same name in q9m68k_firstproc.c
//               (kept separate on purpose; a trap module's static storage needs it as well).
//               - Initialized data ($40): entries [target offset.l, count.l, data] up to the
//                 start of the relocation tables; without relocation tables nothing is copied.
//                 A rest of less than 8 bytes counts as padding.
//               - Relocation ($44): exactly two tables (code pointers: += module start, data
//                 pointers: += data block), each a sequence of runs [high.w, count.w,
//                 count x low.w], offset = high << 16 | low, ended by high = 0 and count = 0.
//               Every read must stay inside the module and every write inside the block.
// Parameter:    Q9_u32 hdrAddr                   module
//               Q9_u32 block                     data block
//               Q9_u32 blockSize                 its size
// Return:       Q9_u32                           0 on success, $CD for a bad table
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_ApplyInitializedData(Q9_u32 hdrAddr, Q9_u32 block, Q9_u32 blockSize)
{
    Q9_u32 modSize  = Q9M_TLinkReadU32BE(hdrAddr + 4UL);                      // module size
    Q9_u32 idataOff = Q9M_TLinkReadU32BE(hdrAddr + Q9M_MH_IDATA);
    Q9_u32 irefsOff = Q9M_TLinkReadU32BE(hdrAddr + Q9M_MH_IREFS);
    Q9_u32 modEnd   = hdrAddr + modSize;
    Q9_u32 p, end;
    Q9_u32 group;
    Q9_u32 relocBase;

    if (idataOff == 0 && irefsOff == 0)
        return 0;   // usual case for plain assembler modules

    if (idataOff >= modSize || irefsOff >= modSize)
        return Q9M_ERR_BMID;   // table outside the module (also for size 0)
    if (idataOff != 0 && irefsOff != 0 && idataOff > irefsOff)
        return Q9M_ERR_BMID;   // initialized data must come first

    // Copy the initialized data, up to the relocation tables.
    if (idataOff != 0 && irefsOff != 0) {
        p = hdrAddr + idataOff;
        end = hdrAddr + irefsOff;
        while (end - p >= 8UL) {
            Q9_u32 dstOff = Q9M_TLinkReadU32BE(p);
            Q9_u32 count  = Q9M_TLinkReadU32BE(p + 4UL);
            Q9_u32 i;

            if (count > end - p - 8UL)
                return Q9M_ERR_BMID;   // data reaches into the relocation tables
            if (dstOff > blockSize || count > blockSize - dstOff)
                return Q9M_ERR_BMID;   // target outside the data block
            for (i = 0; i < count; i++)
                Q9M_SetU8(block + dstOff + i, Q9M_GetU8(p + 8UL + i));
            p += 8UL + count;
        }
    }

    // Apply the two relocation tables (code pointers, then data pointers).
    if (irefsOff != 0) {
        p = hdrAddr + irefsOff;
        for (group = 0; group < 2; group++) {
            relocBase = (group == 0) ? hdrAddr : block;
            for (;;) {
                Q9_u32 ms, count, j;

                if (modEnd - p < 4UL)
                    return Q9M_ERR_BMID;   // table not ended inside the module
                ms    = Q9M_TLinkReadU16BE(p);
                count = Q9M_TLinkReadU16BE(p + 2UL);
                p += 4UL;
                if (ms == 0 && count == 0)
                    break;                 // end of this table
                if (count > (modEnd - p) / 2UL)
                    return Q9M_ERR_BMID;   // run reaches beyond the module
                for (j = 0; j < count; j++) {
                    Q9_u32 fieldOff = (ms << 16) | (Q9_u32)Q9M_TLinkReadU16BE(p);
                    Q9_u32 fieldAddr;
                    Q9_u32 newVal;

                    p += 2UL;
                    if (fieldOff > blockSize || blockSize - fieldOff < 4UL)
                        return Q9M_ERR_BMID;   // pointer field outside the data block
                    fieldAddr = block + fieldOff;
                    // byte by byte (64-bit test host)
                    newVal = Q9M_TLinkReadU32BE(fieldAddr) + relocBase;
                    Q9M_SetU8(fieldAddr + 0, (Q9_u8)(newVal >> 24));
                    Q9M_SetU8(fieldAddr + 1, (Q9_u8)(newVal >> 16));
                    Q9M_SetU8(fieldAddr + 2, (Q9_u8)(newVal >> 8));
                    Q9M_SetU8(fieldAddr + 3, (Q9_u8)newVal);
                }
            }
        }
    }
    return 0;
}

#define Q9M_ERR_MODBSY 0x00D1U   // module busy
#define Q9M_ERR_MNF    0x00DDU   // module not found
#define Q9M_ERR_PARAM  0x00E1U   // bad parameter

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcTLink
// Description:  Q$TLink. The static storage is the module's own size ($38) plus D1 of the
//               caller: a C program passes the room for its argument vector in D1, which the
//               library builds behind its static data. The storage is cleared before the
//               initialized data is applied. On every failure all that was acquired is
//               returned (link, storage).
// Parameter:    Q9_u32 trapNum                   1..15
//               Q9_u32 memOverride               additional static memory (D1)
//               Q9_u32 namePtr                   module name, 0 = remove the handler
//               Q9_u32 *outPastName              receives the address behind the name
//               Q9_u32 *outModPtr                receives the module
//               Q9_u32 *outExecEntry             receives the trap entry
//               Q9_u32 *outInitEntry             receives the init entry ($48)
//               Q9_u32 *outStaticPtr             receives the static storage (A6 for init)
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcTLink(Q9_u32 trapNum, Q9_u32 memOverride, Q9_u32 namePtr,
                  Q9_u32 *outPastName, Q9_u32 *outModPtr, Q9_u32 *outExecEntry,
                  Q9_u32 *outInitEntry, Q9_u32 *outStaticPtr, Q9_u16 *outError)
{
    Q9_u32 p;
    Q9_u32 curProc;
    Q9_u32 slotAddr;
    Q9_u32 hdr;
    Q9_u32 size;
    Q9_u32 staticPtr = 0;
    Q9_u32 grantedSize = 0;

    *outPastName  = 0;
    *outModPtr    = 0;
    *outExecEntry = 0;
    *outInitEntry = 0;
    *outStaticPtr = 0;
    *outError     = 0;

    if (trapNum < 1UL || trapNum > 15UL) {
        *outError = Q9M_ERR_PARAM;
        return 0;
    }

    curProc = Q9M_GetU32(Q9_D_PROC);
    slotAddr = curProc + Q9M_PROCDESC_TRAPTBL_OFF + (trapNum - 1UL) * Q9M_TRAPTBL_ENTRY_SIZE;

    // No name: remove the handler and return its static storage.
    if (namePtr == 0) {
        Q9_u32 oldMod = Q9M_GetU32(slotAddr + Q9M_TRAPTBL_OFF_MODPTR);
        Q9_u32 oldStatic = Q9M_GetU32(slotAddr + Q9M_TRAPTBL_OFF_STATICPTR);
        Q9_u32 oldSize = Q9M_GetU32(curProc + Q9M_TRAPTBL_SIZE_BASE + (trapNum - 1UL) * 4UL);
        if (oldMod != 0)
            Q9M_ModDirUnlinkByHeader(oldMod);
        if (oldStatic != 0 && oldSize != 0)
            Q9M_ProcSRtMem(oldStatic, oldSize);
        Q9M_SetU32(slotAddr + Q9M_TRAPTBL_OFF_MODPTR, 0);
        Q9M_SetU32(slotAddr + Q9M_TRAPTBL_OFF_EXECENTRY, 0);
        Q9M_SetU32(slotAddr + Q9M_TRAPTBL_OFF_STATICPTR, 0);
        Q9M_SetU32(curProc + Q9M_TRAPTBL_SIZE_BASE + (trapNum - 1UL) * 4UL, 0);
        return 1;
    }

    // The name is a plain module name, NUL-terminated (no path).
    p = namePtr;
    while (*(volatile Q9_u8 *)p != 0)
        p++;
    p++;
    *outPastName = p;

    if (Q9M_GetU32(slotAddr + Q9M_TRAPTBL_OFF_MODPTR) != 0) {
        *outError = Q9M_ERR_MODBSY;   // this trap is already in use
        return 0;
    }

    hdr = Q9M_ModDirLinkByName(0, (const char *)(unsigned long)namePtr);
    if (hdr == 0) {
        *outError = Q9M_ERR_MNF;
        return 0;
    }

    *outExecEntry = hdr + Q9M_TLinkReadU32BE(hdr + Q9M_MH_EXEC);
    *outInitEntry = hdr + Q9M_TLinkReadU32BE(hdr + Q9M_MH_INIT);
    *outModPtr    = hdr;

    // Static storage: module size plus D1. Both 0 means the handler needs no storage.
    size = Q9M_TLinkReadU32BE(hdr + Q9M_MH_MEM) + memOverride;

    if (size != 0) {
        Q9_u16 memErr = 0;

        // The allocation is made for the module, often before a normal process is current;
        // the module is the trace context for this one event.
#if defined(Q9M_MEMTRACE_ARENA)
        Q9M_MemTraceSetModule(hdr);
#endif
        if (!Q9M_ProcSRqMem(size, &staticPtr, &grantedSize, &memErr)) {
#if defined(Q9M_MEMTRACE_ARENA)
            Q9M_MemTraceClearModule();
#endif
            Q9M_ModDirUnlinkByHeader(hdr);   // give the link back
            *outModPtr    = 0;
            *outExecEntry = 0;
            *outInitEntry = 0;
            *outError = memErr;
            return 0;
        }
#if defined(Q9M_MEMTRACE_ARENA)
        Q9M_MemTraceClearModule();
#endif
        {
            volatile unsigned char *z = (volatile unsigned char *)staticPtr;
            Q9_u32 n;
            for (n = 0; n < grantedSize; n++)
                z[n] = 0;
        }
        if (Q9M_ApplyInitializedData(hdr, staticPtr, grantedSize) != 0) {
            Q9M_ProcSRtMem(staticPtr, grantedSize);
            Q9M_ModDirUnlinkByHeader(hdr);
            *outModPtr    = 0;
            *outExecEntry = 0;
            *outInitEntry = 0;
            *outError     = Q9M_ERR_BMID;
            return 0;
        }
    }
    *outStaticPtr = staticPtr;

    Q9M_SetU32(slotAddr + Q9M_TRAPTBL_OFF_MODPTR, hdr);
    Q9M_SetU32(slotAddr + Q9M_TRAPTBL_OFF_EXECENTRY, *outExecEntry);
    Q9M_SetU32(slotAddr + Q9M_TRAPTBL_OFF_STATICPTR, staticPtr);
    Q9M_SetU32(curProc + Q9M_TRAPTBL_SIZE_BASE + (trapNum - 1UL) * 4UL,
               staticPtr != 0 ? grantedSize : 0);

    return 1;
}

// Scratch cells for Q9M_SysFTLink (q9m68k_entry.a), after Q9M_VMODUL_RETBUF ($1650..$1663,
// q9m68k_moddir.c).
#ifndef Q9M_TLINK_SCRATCH_TRAPNUM
#define Q9M_TLINK_SCRATCH_TRAPNUM   0x1690UL   // Q9_u32: D0.w in
#define Q9M_TLINK_SCRATCH_MEMOVR    0x1694UL   // Q9_u32: D1.l in
#define Q9M_TLINK_SCRATCH_NAMEPTR   0x1698UL   // Q9_u32: A0 in
#define Q9M_TLINK_SCRATCH_PASTNAME  0x169CUL   // Q9_u32: A0 out
#define Q9M_TLINK_SCRATCH_MODPTR    0x16A0UL   // Q9_u32: A2 out
#define Q9M_TLINK_SCRATCH_EXECENTRY 0x16A4UL   // Q9_u32: A1 out
#define Q9M_TLINK_SCRATCH_INITENTRY 0x16A8UL   // Q9_u32: out, for the jump to the init routine
#define Q9M_TLINK_SCRATCH_STATICPTR 0x16ACUL   // Q9_u32: out, becomes A6 for the init routine
#define Q9M_TLINK_SCRATCH_ERROR     0x16B0UL   // Q9_u32: D1.w out on error
#define Q9M_TLINK_SCRATCH_SUCCESS   0x16B4UL   // Q9_u32: 0 = failure, 1 = success
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysTLinkImpl
// Description:  Bridge from Q9M_SysFTLink to Q9M_ProcTLink.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysTLinkImpl(void)
{
    Q9_u32 trapNum = Q9M_GetU32(Q9M_TLINK_SCRATCH_TRAPNUM);
    Q9_u32 memOvr  = Q9M_GetU32(Q9M_TLINK_SCRATCH_MEMOVR);
    Q9_u32 namePtr = Q9M_GetU32(Q9M_TLINK_SCRATCH_NAMEPTR);
    Q9_u32 pastName = 0, modPtr = 0, execEntry = 0, initEntry = 0, staticPtr = 0;
    Q9_u16 err = 0;

    if (Q9M_ProcTLink(trapNum, memOvr, namePtr, &pastName, &modPtr,
                      &execEntry, &initEntry, &staticPtr, &err)) {
        Q9M_SetU32(Q9M_TLINK_SCRATCH_PASTNAME, pastName);
        Q9M_SetU32(Q9M_TLINK_SCRATCH_MODPTR, modPtr);
        Q9M_SetU32(Q9M_TLINK_SCRATCH_EXECENTRY, execEntry);
        Q9M_SetU32(Q9M_TLINK_SCRATCH_INITENTRY, initEntry);
        Q9M_SetU32(Q9M_TLINK_SCRATCH_STATICPTR, staticPtr);
        Q9M_SetU32(Q9M_TLINK_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_TLINK_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_TLINK_SCRATCH_SUCCESS, 0UL);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcTrapReleaseAll
// Description:  Releases all 15 trap handlers of a process (as Q$TLink without a name). Q$Chain
//               needs it: the new program inherits no trap handler, otherwise its own first
//               Q$TLink for the same trap would fail with "module busy".
// Parameter:    Q9_u32 proc                      process descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_ProcTrapReleaseAll(Q9_u32 proc)
{
    Q9_u32 t;

    if (proc == 0)
        return;
    for (t = 1UL; t <= 15UL; t++) {
        Q9_u32 slot = proc + Q9M_PROCDESC_TRAPTBL_OFF + (t - 1UL) * Q9M_TRAPTBL_ENTRY_SIZE;
        Q9_u32 mod = Q9M_GetU32(slot + Q9M_TRAPTBL_OFF_MODPTR);
        Q9_u32 st  = Q9M_GetU32(slot + Q9M_TRAPTBL_OFF_STATICPTR);
        Q9_u32 sz  = Q9M_GetU32(proc + Q9M_TRAPTBL_SIZE_BASE + (t - 1UL) * 4UL);

        if (mod != 0)
            Q9M_ModDirUnlinkByHeader(mod);
        if (st != 0 && sz != 0)
            Q9M_ProcSRtMem(st, sz);
        Q9M_SetU32(slot + Q9M_TRAPTBL_OFF_MODPTR, 0);
        Q9M_SetU32(slot + Q9M_TRAPTBL_OFF_EXECENTRY, 0);
        Q9M_SetU32(slot + Q9M_TRAPTBL_OFF_STATICPTR, 0);
        Q9M_SetU32(proc + Q9M_TRAPTBL_SIZE_BASE + (t - 1UL) * 4UL, 0);
    }
}
