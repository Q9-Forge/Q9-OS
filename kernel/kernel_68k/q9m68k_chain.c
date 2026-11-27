//-------------------------------------------------------------------------------------------------
// File:         q9m68k_chain.c
//
// Description:  Q$Chain (callcode $05): runs a new program in the calling process, like a fork
//               followed by an exit but without a new process. Open paths stay as they are, so
//               the new program continues with the same input and output. The new program gets
//               the same registers as after Q$Fork.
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
// 26-11-26| 0.11| Q$Chain also drops open intercept frames                                 | cla
// 26-11-26| 0.12| Kernel stack reserve in the process memory                               | cla
// 26-11-27| 0.13| New program in user mode (USP, frame moved to the system stack)          | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Q$Chain   in:  D0.w = type/language (or 0), D1.l = additional memory, D2.l = parameter size,
//                D3.w = number of paths to pass on, D4.w = priority, A0 = module name,
//                A1 = parameters
//           out: does not return; error: carry set, D1.w = error number, the caller continues
//                unchanged
//
// Two rules fix the order of the work:
// 1. A failure must leave the caller intact. Everything new is set up first (link the module,
//    get memory, copy the parameters, build the frame); only then is anything old taken down.
// 2. The old memory block must not be freed while the kernel runs on the stack inside it. The
//    release is therefore a separate function (Q9M_SysChainReleaseImpl), called by the
//    assembler side after it has switched to the stack in the new block.
//
// Not yet done: loading a module from disk when it is not in the module directory (Q$Load is
// not available in the kernel yet); such a module gives "module not found", as with Q$Fork.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

// Q$Chain builds the same process frame as Q$Fork with the same parts (q9m68k_firstproc.c).
extern Q9_u32 Q9M_ModDirLinkByName(Q9_u16 typeLang, const char *name);
extern void   Q9M_ModDirUnlinkByHeader(Q9_u32 hdrAddr);
extern Q9_u32 Q9M_AllocMem(Q9_u32 size);
extern void   Q9M_FreeMem(Q9_u32 addr, Q9_u32 size);
extern void   Q9M_ProcTrapReleaseAll(Q9_u32 proc);   // q9m68k_traplink.c
extern Q9_u32 Q9M_ApplyInitializedData(Q9_u32 hdrAddr, Q9_u32 block, Q9_u32 blockSize);   // 0 = ok
extern Q9_u32 Q9M_ReadHdrU32BE(Q9_u32 addr);
extern void   Q9M_SetFrameReg(Q9_u32 frameBase, Q9_u32 index, Q9_u32 value);
extern Q9_u16 Q9M_ProcIdForDesc(Q9_u32 desc);
extern void   Q9M_AlarmCleanupProcess(Q9_u32 desc);

#ifndef Q9M_E_MNF
#define Q9M_E_MNF    0xDDU
#endif
#ifndef Q9M_E_BMID
#define Q9M_E_BMID   0xCDU   // bad module header
#endif
#ifndef Q9M_E_MEMFUL
#define Q9M_E_MEMFUL 0xCFU
#endif
#ifndef Q9M_E_BPADDR
#define Q9M_E_BPADDR 0xD2U
#endif

#ifndef Q9_D_PROC
#define Q9_D_PROC 0x04CUL
#endif

// Module header fields; must match q9m68k_firstproc.c (wrong values here once made the chained
// process crash with vector 4).
#ifndef Q9M_MH_EXEC
#define Q9M_MH_EXEC  0x30UL
#define Q9M_MH_MEM   0x38UL
#define Q9M_MH_STACK 0x3CUL
#endif

#ifndef Q9M_PROCDESC_SAVEDSP_OFF
#define Q9M_PROCDESC_SAVEDSP_OFF   0x08UL
#endif
#ifndef Q9M_PROCDESC_SIGNAL_OFF
#define Q9M_PROCDESC_SIGNAL_OFF    0x26UL   // pending signal
#define Q9M_PROCDESC_SIGVEC_OFF    0x28UL   // intercept routine
#define Q9M_PROCDESC_SIGDAT_OFF    0x2CUL   // intercept data area
#endif
#ifndef Q9M_PROCDESC_MODHDR_OFF
#define Q9M_PROCDESC_MODHDR_OFF    0x38UL
#endif
#ifndef Q9M_PROCDESC_ICPTDEPTH_OFF
#define Q9M_PROCDESC_ICPTDEPTH_OFF 0x1CCUL  // intercept nesting depth (q9m68k_icpt.c)
#define Q9M_PROCDESC_ICPTFRAME_OFF 0x1D8UL  // frame the next Q$RTE returns to
#endif
#ifndef Q9M_PROCDESC_PRIORITY_OFF
#define Q9M_PROCDESC_PRIORITY_OFF  0x18UL
#endif
#ifndef Q9M_PROCDESC_ALLOCBASE_OFF
#define Q9M_PROCDESC_ALLOCBASE_OFF 0x1B0UL
#define Q9M_PROCDESC_ALLOCSIZE_OFF 0x1B4UL
#endif
#ifndef Q9M_PROCDESC_ENTRYPC_OFF
#define Q9M_PROCDESC_ENTRYPC_OFF   0x1C8UL
#endif

// Frame size and exception frame fields, as for Q$Fork.
#ifndef Q9M_PROCDESC_REGSAVE_SIZE
#define Q9M_PROCDESC_REGSAVE_SIZE 60UL    // d0-d7/a0-a6
#endif
#ifndef Q9M_EXCFRAME_SR_OFF
#define Q9M_EXCFRAME_SR_OFF     0UL
#define Q9M_EXCFRAME_PC_OFF     2UL
#define Q9M_EXCFRAME_FMTVEC_OFF 6UL
#endif
#ifndef Q9M_FAKEFRAME_SIZE
#define Q9M_FAKEFRAME_SIZE (Q9M_PROCDESC_REGSAVE_SIZE + 8UL)
#endif
// Stack reserve for the kernel: service calls run on the stack of the calling process, but the
// module header sizes only cover the program itself. Without it a program with a small stack
// (sysgo) ran over the start of its block into the memory below (the idle process frame).
#ifndef Q9M_PROC_KERNEL_STACK_RESERVE
#define Q9M_PROC_KERNEL_STACK_RESERVE 4096UL   // a size, not a cell address
#endif
// Supervisor state, IPL 0: the timer must be able to interrupt the new program at once.
#ifndef Q9M_INITIAL_SR
#define Q9M_INITIAL_SR 0x2000U
#endif
#ifndef Q9M_A6_BIAS
#define Q9M_A6_BIAS 0x8000UL
#endif

// Scratch cells for the assembler bridge (after Q$Sema at $1B80..$1B97).
#ifndef Q9M_CHAIN_SCRATCH_TYPELANG
#define Q9M_CHAIN_SCRATCH_TYPELANG 0x1BA0UL // Q9_u32: D0.w in
#define Q9M_CHAIN_SCRATCH_ADDMEM   0x1BA4UL // Q9_u32: D1.l in
#define Q9M_CHAIN_SCRATCH_PARAMSZ  0x1BA8UL // Q9_u32: D2.l in
#define Q9M_CHAIN_SCRATCH_NUMPATHS 0x1BACUL // Q9_u32: D3.w in
#define Q9M_CHAIN_SCRATCH_PRIORITY 0x1BB0UL // Q9_u32: D4.w in
#define Q9M_CHAIN_SCRATCH_NAME     0x1BB4UL // Q9_u32: A0 in
#define Q9M_CHAIN_SCRATCH_PARAM    0x1BB8UL // Q9_u32: A1 in
#define Q9M_CHAIN_SCRATCH_ERROR    0x1BBCUL // Q9_u32: D1.w out on error
#define Q9M_CHAIN_SCRATCH_OK       0x1BC0UL // Q9_u32: 0/1
#define Q9M_CHAIN_SCRATCH_OLDBLOCK 0x1BC4UL // Q9_u32: old block, freed later
#define Q9M_CHAIN_SCRATCH_OLDSIZE  0x1BC8UL // Q9_u32: its size
#define Q9M_CHAIN_SCRATCH_OLDMOD   0x1BCCUL // Q9_u32: old primary module
#endif

#ifndef Q9M_CELL_ACCESSORS_PROVIDED
static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
#endif
#ifndef Q9M_CHAIN_BYTE_ACCESSORS
static Q9_u8  Q9M_GetU8(Q9_u32 addr) { return *(volatile Q9_u8 *)addr; }
static void   Q9M_SetU8(Q9_u32 addr, Q9_u8 value) { *(volatile Q9_u8 *)addr = value; }
static Q9_u16 Q9M_GetU16(Q9_u32 addr) { return *(volatile Q9_u16 *)addr; }
static void   Q9M_SetU16(Q9_u32 addr, Q9_u16 value) { *(volatile Q9_u16 *)addr = value; }
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcChain
// Description:  First part of Q$Chain: sets up module, memory and frame of the new program and
//               enters them in the descriptor of the caller. What is left of the old program
//               (memory block, module) is kept in the OLD* cells for Q9M_SysChainReleaseImpl.
// Parameter:    Q9_u16 typeLang                  type/language
//               Q9_u32 addMem                    additional memory
//               Q9_u32 paramSize                 parameter size
//               Q9_u32 namePtr                   module name
//               Q9_u32 paramPtr                  parameters
//               Q9_u16 priorityIn                priority, 0 = keep
//               Q9_u16 numPaths                  number of paths passed on
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success (the saved SP then holds the
//                                                frame of the new program), 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcChain(Q9_u16 typeLang, Q9_u32 addMem, Q9_u32 paramSize,
                  Q9_u32 namePtr, Q9_u32 paramPtr, Q9_u16 priorityIn,
                  Q9_u16 numPaths, Q9_u16 *outError)
{
    Q9_u32 desc = Q9M_GetU32(Q9_D_PROC);
    Q9_u32 hdrAddr, dataSize, stackSize, execOff, totalSize, block;
    Q9_u32 blockTop, spBoundary, frameBase, entryPC;
    Q9_u16 priority;
    Q9_u32 i;

    if (desc == 0UL) {
        *outError = (Q9_u16)Q9M_E_BPADDR;   // no running process to replace
        return 0;
    }

    // Step 1: get everything new. Up to here a failure leaves the caller intact.
    hdrAddr = Q9M_ModDirLinkByName(typeLang, (const char *)(unsigned long)namePtr);
    if (hdrAddr == 0UL) {
        *outError = (Q9_u16)Q9M_E_MNF;
        return 0;
    }

    dataSize  = Q9M_ReadHdrU32BE(hdrAddr + Q9M_MH_MEM);
    stackSize = Q9M_ReadHdrU32BE(hdrAddr + Q9M_MH_STACK);
    execOff   = Q9M_ReadHdrU32BE(hdrAddr + Q9M_MH_EXEC);
    totalSize = dataSize + stackSize + Q9M_PROC_KERNEL_STACK_RESERVE + addMem + paramSize;

    block = Q9M_AllocMem(totalSize);
    if (block == 0UL) {
        Q9M_ModDirUnlinkByHeader(hdrAddr);   // undo the link
        *outError = (Q9_u16)Q9M_E_MEMFUL;
        return 0;
    }

    // Clear the new block, as for Q$Fork.
    {
        volatile unsigned char *z = (volatile unsigned char *)block;
        Q9_u32 n;
        for (n = 0; n < totalSize; n++)
            z[n] = 0;
    }
    if (Q9M_ApplyInitializedData(hdrAddr, block, totalSize) != 0) {
        // Bad initialized data in the module: the caller stays intact.
        Q9M_FreeMem(block, totalSize);
        Q9M_ModDirUnlinkByHeader(hdrAddr);
        *outError = (Q9_u16)Q9M_E_BMID;
        return 0;
    }

    blockTop   = block + totalSize;
    spBoundary = blockTop - paramSize;

    // Copy the parameters now, while the old block still exists: A1 usually points into the
    // parameter area of the old program.
    for (i = 0UL; i < paramSize; i++)
        Q9M_SetU8(spBoundary + i, Q9M_GetU8(paramPtr + i));

    // The start frame is built below the parameters for now: the kernel still runs on the
    // system stack of this process, where the frame belongs. Q9M_SysFChain (q9m68k_entry.a)
    // copies it to the top of the system stack once nothing there is needed any more. The
    // program runs in user mode with its stack pointer (USP) at spBoundary.
    frameBase = spBoundary - Q9M_FAKEFRAME_SIZE;

    // Without a priority from the caller the process keeps its own.
    priority = (priorityIn != 0U)
             ? priorityIn
             : (Q9_u16)Q9M_GetU8(desc + Q9M_PROCDESC_PRIORITY_OFF);

    entryPC = hdrAddr + execOff;

    // Registers as after Q$Fork; the process id stays (same process).
    Q9M_SetFrameReg(frameBase, 0, Q9M_ProcIdForDesc(desc)); // d0.w = process id
    Q9M_SetFrameReg(frameBase, 1, 0);                       // d1.l = group/user
    Q9M_SetFrameReg(frameBase, 2, priority);                // d2.w = priority
    Q9M_SetFrameReg(frameBase, 3, numPaths);                // d3.w = number of paths
    Q9M_SetFrameReg(frameBase, 4, 0);                       // d4.l = undefined
    Q9M_SetFrameReg(frameBase, 5, paramSize);               // d5.l = parameter size
    Q9M_SetFrameReg(frameBase, 6, totalSize);               // d6.l = total memory
    Q9M_SetFrameReg(frameBase, 7, 0);                       // d7.l = undefined
    Q9M_SetFrameReg(frameBase, 8, 0);                       // a0 = undefined
    Q9M_SetFrameReg(frameBase, 9, blockTop);                // a1 = top of memory
    Q9M_SetFrameReg(frameBase, 10, 0);                      // a2 = undefined
    Q9M_SetFrameReg(frameBase, 11, hdrAddr);                // a3 = new primary module
    Q9M_SetFrameReg(frameBase, 12, 0);                      // a4 = undefined
    Q9M_SetFrameReg(frameBase, 13, spBoundary);             // a5 = start of the parameters (= a7)
    Q9M_SetFrameReg(frameBase, 14, block + Q9M_A6_BIAS);    // a6 = data area + $8000

    Q9M_SetU16(frameBase + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_SR_OFF,
               Q9M_USER_SR);
    Q9M_SetU32(frameBase + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF,
               entryPC);
    Q9M_SetU16(frameBase + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_FMTVEC_OFF, 0);

    // Step 2: remember the old program, do not touch it yet.
    Q9M_SetU32(Q9M_CHAIN_SCRATCH_OLDBLOCK, Q9M_GetU32(desc + Q9M_PROCDESC_ALLOCBASE_OFF));
    Q9M_SetU32(Q9M_CHAIN_SCRATCH_OLDSIZE,  Q9M_GetU32(desc + Q9M_PROCDESC_ALLOCSIZE_OFF));
    Q9M_SetU32(Q9M_CHAIN_SCRATCH_OLDMOD,   Q9M_GetU32(desc + Q9M_PROCDESC_MODHDR_OFF));

    // Step 3: switch the descriptor to the new program. Path table, parent, user and process
    // id stay: it is the same process.
    Q9M_SetU32(desc + Q9M_PROCDESC_MODHDR_OFF,    hdrAddr);
    Q9M_SetU32(desc + Q9M_PROCDESC_ALLOCBASE_OFF, block);
    Q9M_SetU32(desc + Q9M_PROCDESC_ALLOCSIZE_OFF, totalSize);
    Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF,   frameBase);
    Q9M_SetU32(desc + Q9M_PROCDESC_USP_OFF,       spBoundary);
    Q9M_SetU32(desc + Q9M_PROCDESC_ENTRYPC_OFF,   entryPC);
    Q9M_SetU8(desc + Q9M_PROCDESC_PRIORITY_OFF,   (Q9_u8)priority);

    // Intercept and pending signal belonged to the old program: the routine points to code
    // that is about to disappear, and open intercept frames lie on the old stack.
    Q9M_SetU16(desc + Q9M_PROCDESC_SIGNAL_OFF, 0U);
    Q9M_SetU32(desc + Q9M_PROCDESC_SIGVEC_OFF, 0UL);
    Q9M_SetU32(desc + Q9M_PROCDESC_SIGDAT_OFF, 0UL);
    Q9M_SetU32(desc + Q9M_PROCDESC_ICPTDEPTH_OFF, 0UL);
    Q9M_SetU32(desc + Q9M_PROCDESC_ICPTFRAME_OFF, 0UL);

    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysChainImpl
// Description:  Bridge for the first part of Q$Chain.
// Parameter:    none (scratch cells)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysChainImpl(void)
{
    Q9_u16 err = 0U;
    int ok;

    Q9M_SetU32(Q9M_CHAIN_SCRATCH_OK, 0UL);
    ok = Q9M_ProcChain((Q9_u16)Q9M_GetU32(Q9M_CHAIN_SCRATCH_TYPELANG),
                       Q9M_GetU32(Q9M_CHAIN_SCRATCH_ADDMEM),
                       Q9M_GetU32(Q9M_CHAIN_SCRATCH_PARAMSZ),
                       Q9M_GetU32(Q9M_CHAIN_SCRATCH_NAME),
                       Q9M_GetU32(Q9M_CHAIN_SCRATCH_PARAM),
                       (Q9_u16)Q9M_GetU32(Q9M_CHAIN_SCRATCH_PRIORITY),
                       (Q9_u16)Q9M_GetU32(Q9M_CHAIN_SCRATCH_NUMPATHS),
                       &err);
    if (!ok) {
        Q9M_SetU32(Q9M_CHAIN_SCRATCH_ERROR, (Q9_u32)err);
        return;
    }
    Q9M_SetU32(Q9M_CHAIN_SCRATCH_OK, 1UL);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysChainReleaseImpl
// Description:  Second part of Q$Chain, called by the assembler side after it has switched to
//               the stack in the new block: alarms and trap handlers of the old program are
//               released, then its module and memory.
// Parameter:    none (scratch cells)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysChainReleaseImpl(void)
{
    Q9_u32 oldBlock = Q9M_GetU32(Q9M_CHAIN_SCRATCH_OLDBLOCK);
    Q9_u32 oldSize  = Q9M_GetU32(Q9M_CHAIN_SCRATCH_OLDSIZE);
    Q9_u32 oldMod   = Q9M_GetU32(Q9M_CHAIN_SCRATCH_OLDMOD);

    // Alarm clean-up of the process life cycle (the kernel owns the alarms directly).
    Q9M_AlarmCleanupProcess(Q9M_GetU32(Q9_D_PROC));
    Q9M_ProcTrapReleaseAll(Q9M_GetU32(Q9_D_PROC));

    if (oldMod != 0UL)
        Q9M_ModDirUnlinkByHeader(oldMod);
    if (oldBlock != 0UL && oldSize != 0UL)
        Q9M_FreeMem(oldBlock, oldSize);

    Q9M_SetU32(Q9M_CHAIN_SCRATCH_OLDBLOCK, 0UL);
    Q9M_SetU32(Q9M_CHAIN_SCRATCH_OLDSIZE, 0UL);
    Q9M_SetU32(Q9M_CHAIN_SCRATCH_OLDMOD, 0UL);
}
