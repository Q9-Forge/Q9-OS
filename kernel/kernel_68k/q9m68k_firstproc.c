//-------------------------------------------------------------------------------------------------
// File:         q9m68k_firstproc.c
//
// Description:  Process creation: kernel processes (Q9M_ProcCreate, idle process), Q$Fork with
//               initialized data, Q$UAcct hooks, debug fork/exec/trace (Q$DFork, Q$DExec),
//               Q$AllPrc and Q$DelPrc.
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
// 26-11-26| 0.11| Q$Fork: kernel stack reserve in the process memory                       | cla
// 26-11-27| 0.12| Descriptor size from q9m68k_config.h; system stack guard                 | cla
// 26-11-27| 0.13| Programs start in user mode (frame on the system stack, P$usp)           | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Every new process gets a start frame on its own stack, so the first start (Q9M_SchedRun) and
// every later switch (timer interrupt) use the same resume path "movem.l (sp)+,d0-d7/a0-a6 /
// rte". Start frame at the saved SP (68 bytes):
//   +$00..$3B  D0-D7/A0-A6 (D0 lowest, A6 at +$38)
//   +$3C       SR (2)  $2000: supervisor, IPL 0 (the timer may interrupt at once)
//   +$3E       PC (4)  entry point
//   +$42       format/vector word (2)  $0000 (format 0)
// A6 is not a free register in kernel processes: compiled kernel C code expects its runtime data
// pointer there (stack check), so the slot gets the current A6 (Q9M_GetA6).
//
// Process descriptor fields used here (offsets below): P$ID ($00, word; other modules read the
// id there), user ($14), priority ($19), state ($1D: 'a' active, 'w' waiting, 'z' zombie,
// 's' sleeping, 'i' idle), saved SP, module header, path table P$Path ($168, 32 words), default
// directories ($148), allocation base/size, parent, exit status, sleep ticks, entry PC, debug
// fields. A free pool slot carries its free-list link at offset 0.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

extern Q9_u32 Q9M_AllocMem(Q9_u32 requestedSize);
extern void   Q9M_FreeMem(Q9_u32 addr, Q9_u32 size);
extern void   Q9M_SchedInsert(Q9_u32 desc);  // q9m68k_sched.c: age = priority, into the active queue
extern Q9_u32 Q9M_GetA6(void);  // q9m68k_entry.a: current A6 (kernel runtime data)
extern Q9_u32 Q9M_ModDirLinkByName(Q9_u16 desiredTyLang, const char *name);   // q9m68k_moddir.c
extern Q9_u32 Q9M_ModDirUnlinkByHeader(Q9_u32 hdrAddr);                       // q9m68k_moddir.c
extern Q9_u32 Q9M_ProcLookup(Q9_u16 pid);                                     // q9m68k_procapi.c
extern Q9_u16 Q9M_ProcIdForDesc(Q9_u32 desc);                                 // q9m68k_procapi.c
extern void   Q9M_SchedRemove(Q9_u32 desc);                                   // q9m68k_sched.c
extern void   Q9M_WaitQInsert(Q9_u32 desc);                                   // q9m68k_sched.c
extern void   Q9M_WaitQRemove(Q9_u32 desc);                                   // q9m68k_sched.c
extern Q9_u32 Q9M_SchedFirstPick(void);                                       // q9m68k_sched.c

// Q$UAcct cells (see Q9M_UAcctForkFinish).
#ifndef Q9M_SSVC_EXTERNAL_BASE
#define Q9M_SSVC_EXTERNAL_BASE  0x1400UL   // 256-byte marker table, q9m68k_ssvc.c
#endif
#ifndef Q9M_UACCT_CALLCODE
#define Q9M_UACCT_CALLCODE      0x59UL
#endif
#ifndef Q9M_UACCT_SCRATCH_DESC
#define Q9M_UACCT_SCRATCH_DESC  0x25A0UL   // Q9_u32: deferred child descriptor or request
#endif
#ifndef Q9M_UACCT_SCRATCH_ERROR
#define Q9M_UACCT_SCRATCH_ERROR 0x25A4UL   // Q9_u32: D1.w of Q$UAcct on carry, else 0
#endif
#ifndef Q9M_UACCT_SCRATCH_STUB
#define Q9M_UACCT_SCRATCH_STUB  0x25A8UL   // Q9_u32: address of Q9M_UAcctExitStub
#endif
#ifndef Q9M_UACCT_DEFER_REQUEST
#define Q9M_UACCT_DEFER_REQUEST 0x55AC0001UL  // "defer insertion" mark; odd, never a descriptor
#endif
int Q9M_UAcctInstalled(void);

#ifndef Q9M_PROCPOOL_FREE_ADDR
#define Q9M_PROCPOOL_FREE_ADDR 0x120CUL   // q9m68k_tables.c
#endif

// Field offsets; a 64-bit test host overrides them.
#ifndef Q9M_READYQ_NEXT_OFF
#define Q9M_READYQ_NEXT_OFF      0x30UL
#endif
#ifndef Q9M_READYQ_PREV_OFF
#define Q9M_READYQ_PREV_OFF      0x34UL
#endif
#define Q9M_PROCDESC_STATE_OFF   0x1DUL
#ifndef Q9M_PROCDESC_PRIORITY_OFF
#define Q9M_PROCDESC_PRIORITY_OFF 0x19UL   // q9m68k_sched.c
#endif
#ifndef Q9M_PROCDESC_PARENT_OFF
#define Q9M_PROCDESC_PARENT_OFF  0x1B8UL   // parent descriptor, 0 = none
#endif
#ifndef Q9M_PROCDESC_MODHDR_OFF
#define Q9M_PROCDESC_MODHDR_OFF  0x38UL    // module header, 0 = no module
#endif
#ifndef Q9M_PROCDESC_EXITSTATUS_OFF
#define Q9M_PROCDESC_EXITSTATUS_OFF 0x1C0UL   // exit status for Q$Wait (state 'z')
#endif
#ifndef Q9M_PROCDESC_SLEEPTICKS_OFF
#define Q9M_PROCDESC_SLEEPTICKS_OFF 0x1C4UL   // remaining sleep ticks (state 's')
#endif
#ifndef Q9M_PROCDESC_SAVEDSP_OFF
#define Q9M_PROCDESC_SAVEDSP_OFF 0x08UL
#endif
#ifndef Q9M_PROCDESC_ID_OFF
extern Q9_u16 Q9M_ProcIdForDesc(Q9_u32 desc);  // q9m68k_procapi.c

// P$ID: process id as a word at $00. Drivers read it there, e.g. to wake a waiting reader
// with Q$Send.
#define Q9M_PROCDESC_ID_OFF      0x00UL
// User ($14, two words: group high, user low); written by Q$SUser, read by Q$ID.
#ifndef Q9M_PROCDESC_USER_OFF
#define Q9M_PROCDESC_USER_OFF    0x14UL
#endif
// P$Path: 32 path numbers of 2 bytes; the index is the path number.
#define Q9M_PROCDESC_PATH_OFF    0x168UL
#define Q9M_PROCDESC_PATH_COUNT  32UL
// Default directories right before P$Path (32 bytes: data directory, then execution directory).
#ifndef Q9M_PROCDESC_DIO_OFF
#define Q9M_PROCDESC_DIO_OFF     0x148UL
#endif
#define Q9M_PROCDESC_DIO_SIZE    32UL
// Extra users of I/O manager paths (q9m68k_procend.c).
#ifndef Q9M_FORK_MGRREF_ADDR
#define Q9M_FORK_MGRREF_ADDR 0x2500UL
#endif

// Native path pool, for the reference counts of inherited paths.
#ifndef Q9M_FORK_PATHPOOL_BASE_ADDR
#define Q9M_FORK_PATHPOOL_BASE_ADDR 0x1214UL
#endif
#define Q9M_FORK_PATHDESC_SIZE      256UL
#define Q9M_FORK_PATHDESC_REF_OFF   0x04UL
#ifndef Q9M_FORK_SCRATCH_NUMPATHS
#define Q9M_FORK_SCRATCH_NUMPATHS 0x1284UL
#endif
#endif
#ifndef Q9M_PROCDESC_ENTRYPC_OFF
#define Q9M_PROCDESC_ENTRYPC_OFF 0x1C8UL
#endif
#ifndef Q9M_PROCDESC_ALLOCBASE_OFF
#define Q9M_PROCDESC_ALLOCBASE_OFF 0x1B0UL   // own data/stack block, 0 = none
#endif
#ifndef Q9M_PROCDESC_ALLOCSIZE_OFF
#define Q9M_PROCDESC_ALLOCSIZE_OFF 0x1B4UL
#endif
#define Q9M_PROCDESC_STATE_ACTIVE 'a'
#define Q9M_PROCDESC_STATE_ZOMBIE 'z'
#define Q9M_PROCDESC_STATE_WAITING 'w'
#define Q9M_PROCDESC_STATE_SLEEPING 's'
#define Q9M_PROCDESC_STATE_IDLE 'i'
// Cell of the idle descriptor (Q9M_IdleProcDesc equ $1F8C in q9m68k_entry.a).
#ifndef Q9M_IDLEPROCDESC_ADDR
#define Q9M_IDLEPROCDESC_ADDR 0x1F8CUL
#endif

// Q$DFork keeps the child allocated but outside the ready queue. The register image uses the
// start frame layout plus A7: D0-D7/A0-A6, A7, SR, PC, format/vector word (72 bytes).
#ifndef Q9M_DEBUGFORK_E_BPADDR
#define Q9M_DEBUGFORK_E_BPADDR 0x00D2U
#endif
#ifndef Q9M_DEBUGFORK_REGIMAGE_SIZE
#define Q9M_DEBUGFORK_REGIMAGE_SIZE 72UL
#endif
// Debug fields at $2C0.. (above the trap size table $280 + 4 x (trap - 1), q9m68k_traplink.c,
// below $3AC). The same values are used in q9m68k_procend.c.
#ifndef Q9M_PROCDESC_DBGREG_OFF
#define Q9M_PROCDESC_DBGREG_OFF 0x2C0UL      // register buffer of the debugger (72 bytes)
#define Q9M_PROCDESC_DBGPAR_OFF 0x2C4UL      // debugger parent, 0 = no debug child
#define Q9M_PROCDESC_DBGINSTR_OFF 0x2C8UL    // remaining instruction budget, 0 = continuous
#endif
#ifndef Q9M_PROCDESC_DBGTOTAL_OFF
#define Q9M_PROCDESC_DBGTOTAL_OFF 0x2CCUL    // instructions executed since Q$DFork (D0.l of Q$DExec)
#define Q9M_PROCDESC_DBGBPS_OFF   0x2D0UL    // breakpoint list (addresses, 4 bytes each)
#define Q9M_PROCDESC_DBGBPN_OFF   0x2D4UL    // number of breakpoints
#endif
#define Q9M_DEBUGEXEC_E_PRCABT 0x00E4UL      // $E4: the child exited / was aborted
#ifndef Q9_D_PROC
#define Q9_D_PROC 0x04CUL
#endif

static Q9_u32 Q9M_GetU32(Q9_u32 addr);
static Q9_u8  Q9M_GetU8(Q9_u32 addr);
static void   Q9M_SetU8(Q9_u32 addr, Q9_u8 value);
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value);

Q9_u32 Q9M_ProcFork(Q9_u16 typeLang, Q9_u32 addMem, Q9_u32 paramSize,
                    Q9_u32 namePtr, Q9_u32 paramPtr, Q9_u16 priority,
                    Q9_u16 *outError);

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_DebugUserA7
// Description:  A7 of a stopped process for the debugger: a program in user mode has it in
//               P$usp; code in supervisor mode (kernel processes) on the stack above its frame.
// Parameter:    Q9_u32 desc                      process descriptor
//               Q9_u32 frame                     saved register set (status register at +60)
//               Q9_u32 supervisorA7              A7 for code in supervisor mode
// Return:       Q9_u32                           A7 of the process
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_DebugUserA7(Q9_u32 desc, Q9_u32 frame, Q9_u32 supervisorA7)
{
    Q9_u16 sr = (Q9_u16)((Q9M_GetU8(frame + 60UL) << 8) | Q9M_GetU8(frame + 61UL));

    if ((sr & 0x2000U) != 0U)
        return supervisorA7;
    return Q9M_GetU32(desc + Q9M_PROCDESC_USP_OFF);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcDebugFork
// Description:  Q$DFork: forks a child, publishes its 72-byte register image into the debugger's
//               buffer (A7 derived from the stack after the restore) and parks the child as
//               waiting, outside the ready queue, until Q$DExec.
// Parameter:    as Q9M_ProcFork, plus
//               Q9_u32 registerBuffer            debugger register buffer
// Return:       Q9_u32                           child process id, 0 on failure
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcDebugFork(Q9_u16 typeLang, Q9_u32 addMem, Q9_u32 paramSize,
                         Q9_u32 namePtr, Q9_u32 paramPtr, Q9_u16 priority,
                         Q9_u32 registerBuffer, Q9_u16 *outError)
{
    Q9_u32 pid;
    Q9_u32 desc;
    Q9_u32 frame;
    Q9_u32 i;

    *outError = 0;
    if (registerBuffer == 0) {
        *outError = Q9M_DEBUGFORK_E_BPADDR;
        return 0;
    }

    pid = Q9M_ProcFork(typeLang, addMem, paramSize, namePtr, paramPtr,
                       priority, outError);
    if (pid == 0)
        return 0;

    desc = Q9M_ProcLookup((Q9_u16)pid);
    if (desc == 0) {
        *outError = Q9M_DEBUGFORK_E_BPADDR;
        return 0;
    }
    frame = Q9M_GetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF);
    if (frame == 0) {
        *outError = Q9M_DEBUGFORK_E_BPADDR;
        return 0;
    }

    for (i = 0; i < 60UL; ++i)
        Q9M_SetU8(registerBuffer + i, Q9M_GetU8(frame + i));
    for (i = 0; i < 4UL; ++i)
        Q9M_SetU8(registerBuffer + 60UL + i,
                  (Q9_u8)(Q9M_DebugUserA7(desc, frame, frame + 68UL) >> (24UL - i * 8UL)));
    for (i = 0; i < 8UL; ++i)
        Q9M_SetU8(registerBuffer + 64UL + i, Q9M_GetU8(frame + 60UL + i));
    Q9M_SetU32(desc + Q9M_PROCDESC_DBGREG_OFF, registerBuffer);
    Q9M_SetU32(desc + Q9M_PROCDESC_DBGPAR_OFF, Q9M_GetU32(Q9_D_PROC));
    Q9M_SetU32(desc + Q9M_PROCDESC_DBGINSTR_OFF, 0UL);

    Q9M_SchedRemove(desc);
    Q9M_SetU8(desc + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_WAITING);
    return pid;
}

// Q$AllPrc and Q$DelPrc scratch cells (after the Q$GPrDBT block $194C..$1950, q9m68k_procapi.c).
#ifndef Q9M_ALLPRC_SCRATCH_DESC
#define Q9M_ALLPRC_SCRATCH_DESC    0x1954UL // Q9_u32: A2 out
#define Q9M_ALLPRC_SCRATCH_ERROR   0x1958UL // Q9_u32: D1.w out on error
#define Q9M_ALLPRC_SCRATCH_SUCCESS 0x195CUL // Q9_u32: 0/1
#endif
#ifndef Q9M_DELPRC_SCRATCH_PID
#define Q9M_DELPRC_SCRATCH_PID     0x1960UL // Q9_u32: D0.w in
#define Q9M_DELPRC_SCRATCH_ERROR   0x1964UL // Q9_u32: D1.w out on error
#define Q9M_DELPRC_SCRATCH_SUCCESS 0x1968UL // Q9_u32: 0/1
#endif

// Stack of a kernel process. A trap from a process runs the whole service call chain on the
// caller's own stack (the caller is already in supervisor state), plus a timer frame at the
// deepest point and the unknown stack needs of an I/O manager entered from a test process.
// Smaller sizes (2 KB, 4 KB, 8 KB) caused silent hangs.
#define Q9M_PROC_STACK_SIZE 32768UL

// Start frame geometry (see the file header).
#define Q9M_PROCDESC_REGSAVE_SIZE 60UL   // movem.l d0-d7/a0-a6 = 15 registers x 4 bytes
#define Q9M_REGSAVE_A6_OFF         0x38UL // A6 is the last register of the list
#define Q9M_EXCFRAME_SR_OFF        0x00UL
#define Q9M_EXCFRAME_PC_OFF        0x02UL
#define Q9M_EXCFRAME_FMTVEC_OFF    0x06UL
#define Q9M_EXCFRAME_SIZE          0x08UL
#define Q9M_FAKEFRAME_SIZE  (Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_SIZE)  // 68
#define Q9M_INITIAL_SR 0x2000U   // supervisor, IPL 0
// Stack reserve for the kernel: service calls run on the stack of the calling process, but the
// module header sizes only cover the program itself. Without it a program with a small stack
// (sysgo) ran over the start of its block into the memory below (the idle process frame).
#ifndef Q9M_PROC_KERNEL_STACK_RESERVE
#define Q9M_PROC_KERNEL_STACK_RESERVE 4096UL   // a size, not a cell address
#endif

// Module header offsets.
#ifndef Q9M_MH_EXEC
#define Q9M_MH_EXEC  0x30UL
#endif
#ifndef Q9M_MH_MEM
#define Q9M_MH_MEM   0x38UL
#endif
#ifndef Q9M_MH_STACK
#define Q9M_MH_STACK 0x3CUL
#endif
// Initialized data and its relocation table (0 = none; plain assembler modules have neither).
#ifndef Q9M_MH_IDATA
#define Q9M_MH_IDATA 0x40UL
#endif
#ifndef Q9M_MH_IREFS
#define Q9M_MH_IREFS 0x44UL
#endif

// Descriptor pool (q9m68k_tables.c), used for the process id.
// Q9M_PROCDESC_SIZE: q9m68k_config.h
#ifndef Q9M_PROCPOOL_BASE_ADDR
#define Q9M_PROCPOOL_BASE_ADDR 0x1204UL
#endif

#define Q9M_E_MNF     0x00DDU   // module not found
#define Q9M_E_MEMFUL  0x00CFU   // memory full
#define Q9M_E_PRCFUL  0x00E5U   // process table full
#define Q9M_E_BMID    0x00CDU   // bad module (invalid initialized data tables)
#define Q9M_E_PRCID   0x00E0U   // invalid process id

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }
static Q9_u16 Q9M_GetU16(Q9_u32 addr) { return *(volatile Q9_u16 *)addr; }
static void   Q9M_SetU16(Q9_u32 addr, Q9_u16 value) { *(volatile Q9_u16 *)addr = value; }
static Q9_u8  Q9M_GetU8(Q9_u32 addr) { return *(volatile Q9_u8 *)addr; }
static void   Q9M_SetU8(Q9_u32 addr, Q9_u8 value) { *(volatile Q9_u8 *)addr = value; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ReadHdrU32BE / Q9M_ReadHdrU16BE
// Description:  Byte-wise big-endian read from module data (host independent, any alignment).
//               The 32-bit form is also used by q9m68k_chain.c.
// Parameter:    Q9_u32 addr                      address
// Return:       value
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ReadHdrU32BE(Q9_u32 addr)
{
    const Q9_u8 *p = (const Q9_u8 *)addr;
    return ((Q9_u32)p[0] << 24) | ((Q9_u32)p[1] << 16) | ((Q9_u32)p[2] << 8) | (Q9_u32)p[3];
}

static Q9_u16 Q9M_ReadHdrU16BE(Q9_u32 addr)
{
    const Q9_u8 *p = (const Q9_u8 *)addr;
    return (Q9_u16)(((Q9_u32)p[0] << 8) | (Q9_u32)p[1]);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SetFrameReg / Q9M_GetFrameReg
// Description:  Write/read register regIndex (0-7 = D0-D7, 8-14 = A0-A6, 15 = A7 in a debug
//               image) of a saved register set. Byte-wise: the registers are 4 bytes wide, a
//               Q9_u32 on a 64-bit host is wider. Also used by q9m68k_chain.c and q9m68k_icpt.c.
// Parameter:    Q9_u32 frameBase                 register set
//               Q9_u32 regIndex                  register
//               Q9_u32 value                     value (set only)
// Return:       void / Q9_u32 value
//-------------------------------------------------------------------------------------------------
void Q9M_SetFrameReg(Q9_u32 frameBase, Q9_u32 regIndex, Q9_u32 value)
{
    Q9_u32 addr = frameBase + regIndex * 4UL;

    Q9M_SetU8(addr + 0, (Q9_u8)(value >> 24));
    Q9M_SetU8(addr + 1, (Q9_u8)(value >> 16));
    Q9M_SetU8(addr + 2, (Q9_u8)(value >> 8));
    Q9M_SetU8(addr + 3, (Q9_u8)value);
}

Q9_u32 Q9M_GetFrameReg(Q9_u32 frameBase, Q9_u32 regIndex)
{
    Q9_u32 addr = frameBase + regIndex * 4UL;

    return ((Q9_u32)Q9M_GetU8(addr + 0) << 24)
         | ((Q9_u32)Q9M_GetU8(addr + 1) << 16)
         | ((Q9_u32)Q9M_GetU8(addr + 2) << 8)
         | (Q9_u32)Q9M_GetU8(addr + 3);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcStackGuardSet
// Description:  Writes the guard long "Jimi" at the lowest address of the system stack in the
//               descriptor (as the reference kernel). Host tests with descriptors smaller than
//               the field part have no system stack.
// Parameter:    Q9_u32 desc                      descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ProcStackGuardSet(Q9_u32 desc)
{
#if Q9M_PROCDESC_SIZE > Q9M_PROCDESC_SYSSTK_OFF
    Q9M_SetU32(desc + Q9M_PROCDESC_SYSSTK_OFF, Q9M_SYSSTK_GUARD);
#else
    (void)desc;
#endif
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcPoolAlloc
// Description:  Takes a descriptor from the process free list and sets the guard of its system
//               stack. The development kernel resets the per-process trace depth ($3E0) of the
//               slot (target only; host tests use smaller slots).
// Parameter:    none
// Return:       Q9_u32                           descriptor, 0 if the pool is used up
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_ProcPoolAlloc(void)
{
    Q9_u32 head = Q9M_GetU32(Q9M_PROCPOOL_FREE_ADDR);

    if (head == 0)
        return 0;

    Q9M_SetU32(Q9M_PROCPOOL_FREE_ADDR, Q9M_GetU32(head));
#if defined(_OSK) && defined(Q9M_DEBUG)
    *(volatile unsigned char *)(head + 0x3E0UL) = 0;
#endif
    Q9M_ProcStackGuardSet(head);
    return head;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcPoolAbortAlloc
// Description:  Puts a descriptor back into the free list (aborted creation, Q$DelPrc).
// Parameter:    Q9_u32 desc                      descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ProcPoolAbortAlloc(Q9_u32 desc)
{
    Q9M_SetU32(desc, Q9M_GetU32(Q9M_PROCPOOL_FREE_ADDR));
    Q9M_SetU32(Q9M_PROCPOOL_FREE_ADDR, desc);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcCreate
// Description:  Creates a kernel process: descriptor, own stack, start frame at the top of the
//               stack, active state, ready queue. Nothing is switched here; Q9M_CInit starts
//               the first process.
// Parameter:    Q9_u32 entryPC                   entry point
//               Q9_u8 priority                   priority
// Return:       Q9_u32                           descriptor, 0 if pool or arena is used up
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcCreate(Q9_u32 entryPC, Q9_u8 priority)
{
    Q9_u32 desc = Q9M_ProcPoolAlloc();
    Q9_u32 stackBase;
    Q9_u32 frameBase;
    Q9_u32 i;

    if (desc == 0)
        return 0;

    stackBase = Q9M_AllocMem(Q9M_PROC_STACK_SIZE);
    if (stackBase == 0) {
        Q9M_ProcPoolAbortAlloc(desc);
        return 0;
    }

    // The stack grows down: the start frame sits right below the end of the block.
    frameBase = stackBase + Q9M_PROC_STACK_SIZE - Q9M_FAKEFRAME_SIZE;

    for (i = 0; i < Q9M_PROCDESC_REGSAVE_SIZE; i += 4)
        Q9M_SetU32(frameBase + i, 0);   // D0-D7/A0-A6 cleared

    Q9M_SetU32(frameBase + Q9M_REGSAVE_A6_OFF, Q9M_GetA6());   // see the file header

    Q9M_SetU16(frameBase + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_SR_OFF, Q9M_INITIAL_SR);
    Q9M_SetU32(frameBase + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF, entryPC);
    Q9M_SetU16(frameBase + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_FMTVEC_OFF, 0);

    Q9M_SetU8(desc + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ACTIVE);
    Q9M_SetU16(desc + Q9M_PROCDESC_ID_OFF, Q9M_ProcIdForDesc(desc));
    Q9M_SetU8(desc + Q9M_PROCDESC_PRIORITY_OFF, priority);
    Q9M_SetU32(desc + Q9M_PROCDESC_PARENT_OFF, 0);
    // User 0.0 = super user; pool slots are not cleared, so a reused slot would keep the old id.
    Q9M_SetU32(desc + Q9M_PROCDESC_USER_OFF, 0);
    Q9M_SetU32(desc + Q9M_PROCDESC_MODHDR_OFF, 0);
    Q9M_SetU32(desc + Q9M_PROCDESC_ALLOCBASE_OFF, stackBase);
    Q9M_SetU32(desc + Q9M_PROCDESC_ALLOCSIZE_OFF, Q9M_PROC_STACK_SIZE);
    Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF, frameBase);
    Q9M_SetU32(desc + Q9M_PROCDESC_ENTRYPC_OFF, entryPC);

    Q9M_SchedInsert(desc);

    return desc;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcCreateIdle
// Description:  Creates the permanent idle process (code: "bra self", SR with IPL 0). When the
//               ready queue is empty, Q$Exit/Q$Wait/Q$Sleep switch to it instead of halting, so
//               the timer can still wake sleepers; waking stays with the normal timer
//               reschedule path. The idle descriptor never enters the ready queue; it is reached
//               only through its fixed cell, which this function sets.
// Parameter:    Q9_u32 entryPC                   idle loop
// Return:       Q9_u32                           descriptor, 0 on failure (the cell stays 0)
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcCreateIdle(Q9_u32 entryPC)
{
    Q9_u32 desc = Q9M_ProcPoolAlloc();
    Q9_u32 stackBase;
    Q9_u32 frameBase;
    Q9_u32 i;

    if (desc == 0)
        return 0;

    stackBase = Q9M_AllocMem(Q9M_PROC_STACK_SIZE);
    if (stackBase == 0) {
        Q9M_ProcPoolAbortAlloc(desc);
        return 0;
    }

    frameBase = stackBase + Q9M_PROC_STACK_SIZE - Q9M_FAKEFRAME_SIZE;

    for (i = 0; i < Q9M_PROCDESC_REGSAVE_SIZE; i += 4)
        Q9M_SetU32(frameBase + i, 0);
    Q9M_SetU32(frameBase + Q9M_REGSAVE_A6_OFF, Q9M_GetA6());

    Q9M_SetU16(frameBase + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_SR_OFF, Q9M_INITIAL_SR);
    Q9M_SetU32(frameBase + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF, entryPC);
    Q9M_SetU16(frameBase + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_FMTVEC_OFF, 0);

    Q9M_SetU8(desc + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_IDLE);
    Q9M_SetU16(desc + Q9M_PROCDESC_ID_OFF, Q9M_ProcIdForDesc(desc));
    Q9M_SetU8(desc + Q9M_PROCDESC_PRIORITY_OFF, 0);
    Q9M_SetU32(desc + Q9M_PROCDESC_PARENT_OFF, 0);
    Q9M_SetU32(desc + Q9M_PROCDESC_USER_OFF, 0);
    Q9M_SetU32(desc + Q9M_PROCDESC_MODHDR_OFF, 0);
    Q9M_SetU32(desc + Q9M_PROCDESC_ALLOCBASE_OFF, stackBase);
    Q9M_SetU32(desc + Q9M_PROCDESC_ALLOCSIZE_OFF, Q9M_PROC_STACK_SIZE);
    Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF, frameBase);
    Q9M_SetU32(desc + Q9M_PROCDESC_ENTRYPC_OFF, entryPC);

    Q9M_SetU32(Q9M_IDLEPROCDESC_ADDR, desc);

    return desc;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ApplyInitializedData
// Description:  Copies the initialized data of a module into the new data block and relocates
//               its pointers. Every access is bounds checked.
//               Initialized data ($40): entries [target offset.l, count.l, count bytes] up to the
//               start of the relocation table; without that table there is no end and nothing
//               is copied. Fewer than 8 bytes before the table are padding.
//               Relocation table ($44): exactly two tables (code pointers: value += module
//               start; data pointers: value += data block), each a series of runs
//               [high.w, count.w, count x low.w], offset = high << 16 | low, ended by 0/0.
// Parameter:    Q9_u32 hdrAddr                   module header
//               Q9_u32 block                     data block (unbiased base)
//               Q9_u32 blockSize                 size of the block
// Return:       Q9_u32                           0 on success, $CD (bad module) on any violation
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ApplyInitializedData(Q9_u32 hdrAddr, Q9_u32 block, Q9_u32 blockSize)
{
    Q9_u32 modSize  = Q9M_ReadHdrU32BE(hdrAddr + 4UL);   // module size
    Q9_u32 idataOff = Q9M_ReadHdrU32BE(hdrAddr + Q9M_MH_IDATA);
    Q9_u32 irefsOff = Q9M_ReadHdrU32BE(hdrAddr + Q9M_MH_IREFS);
    Q9_u32 modEnd   = hdrAddr + modSize;
    Q9_u32 p, end;
    Q9_u32 group;
    Q9_u32 relocBase;

    if (idataOff == 0 && irefsOff == 0)
        return 0;   // no initialized data

    if (idataOff >= modSize || irefsOff >= modSize)
        return Q9M_E_BMID;   // table outside the module (also for size 0)
    if (idataOff != 0 && irefsOff != 0 && idataOff > irefsOff)
        return Q9M_E_BMID;   // data must come before the relocation table

    // Copy the initialized data, up to the relocation table.
    if (idataOff != 0 && irefsOff != 0) {
        p = hdrAddr + idataOff;
        end = hdrAddr + irefsOff;
        while (end - p >= 8UL) {
            Q9_u32 dstOff = Q9M_ReadHdrU32BE(p);
            Q9_u32 count  = Q9M_ReadHdrU32BE(p + 4UL);
            Q9_u32 i;

            if (count > end - p - 8UL)
                return Q9M_E_BMID;   // payload reaches into the relocation table
            if (dstOff > blockSize || count > blockSize - dstOff)
                return Q9M_E_BMID;   // target outside the data block
            for (i = 0; i < count; i++)
                Q9M_SetU8(block + dstOff + i, Q9M_GetU8(p + 8UL + i));
            p += 8UL + count;
        }
    }

    // Relocate: code pointers first, then data pointers.
    if (irefsOff != 0) {
        p = hdrAddr + irefsOff;
        for (group = 0; group < 2; group++) {
            relocBase = (group == 0) ? hdrAddr : block;
            for (;;) {
                Q9_u32 ms, count, j;

                if (modEnd - p < 4UL)
                    return Q9M_E_BMID;   // table not ended inside the module
                ms    = Q9M_ReadHdrU16BE(p);
                count = Q9M_ReadHdrU16BE(p + 2UL);
                p += 4UL;
                if (ms == 0 && count == 0)
                    break;                     // end of this table
                if (count > (modEnd - p) / 2UL)
                    return Q9M_E_BMID;   // run reaches beyond the module
                for (j = 0; j < count; j++) {
                    Q9_u32 fieldOff = (ms << 16) | (Q9_u32)Q9M_ReadHdrU16BE(p);
                    Q9_u32 fieldAddr;
                    Q9_u32 newVal;

                    p += 2UL;
                    if (fieldOff > blockSize || blockSize - fieldOff < 4UL)
                        return Q9M_E_BMID;   // pointer field outside the data block
                    fieldAddr = block + fieldOff;
                    newVal = Q9M_ReadHdrU32BE(fieldAddr) + relocBase;   // byte-wise (64-bit host)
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

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcFork
// Description:  Q$Fork: links the module (same search as Q$Link), allocates one block of data
//               size + stack size + D1 + parameter size, clears it, applies the initialized
//               data, copies the parameters to the top and builds the start frame. Layout from
//               high to low: block top (A1), parameters, parameter start = initial SP = A5,
//               stack, data, block (A6 = block + $8000: linked programs address their data
//               with a -$8000 bias). The child inherits priority (if D4 is 0), user, the first
//               D3 paths (with reference counts) and the default directories. SR stays
//               supervisor. With Q$UAcct installed the insertion into the ready queue is
//               deferred.
// Parameter:    Q9_u16 typeLang                  type/language (D0.w)
//               Q9_u32 addMem                    additional memory (D1.l)
//               Q9_u32 paramSize                 parameter size (D2.l)
//               Q9_u32 namePtr                   module name (A0)
//               Q9_u32 paramPtr                  parameters (A1)
//               Q9_u16 priorityIn                priority (D4.w), 0 = inherit
//               Q9_u16 *outError                 receives the error number
// Return:       Q9_u32                           child process id (pool index + 1), 0 on failure
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcFork(Q9_u16 typeLang, Q9_u32 addMem, Q9_u32 paramSize,
                     Q9_u32 namePtr, Q9_u32 paramPtr, Q9_u16 priorityIn,
                     Q9_u16 *outError)
{
    Q9_u32 hdrAddr;
    Q9_u32 dataSize, stackSize, execOff;
    Q9_u32 totalSize;
    Q9_u32 block;
    Q9_u32 desc;
    Q9_u32 frameBase;
    Q9_u32 blockTop, spBoundary, entryPC;
    Q9_u16 priority;
    Q9_u32 i;
    Q9_u32 pid;
    Q9_u32 parentDesc;

    // The caller becomes the parent; read before any descriptor change (0 = no process).
    parentDesc = Q9M_GetU32(Q9_D_PROC);

    hdrAddr = Q9M_ModDirLinkByName(typeLang, (const char *)(unsigned long)namePtr);
    if (hdrAddr == 0) {
        *outError = (Q9_u16)Q9M_E_MNF;
        return 0;
    }

    dataSize  = Q9M_ReadHdrU32BE(hdrAddr + Q9M_MH_MEM);
    stackSize = Q9M_ReadHdrU32BE(hdrAddr + Q9M_MH_STACK);
    execOff   = Q9M_ReadHdrU32BE(hdrAddr + Q9M_MH_EXEC);

    totalSize = dataSize + stackSize + Q9M_PROC_KERNEL_STACK_RESERVE + addMem + paramSize;

    block = Q9M_AllocMem(totalSize);
    if (block == 0) {
        Q9M_ModDirUnlinkByHeader(hdrAddr); // undo the link
        *outError = (Q9_u16)Q9M_E_MEMFUL;
        return 0;
    }

    // Uninitialized static data must be 0 (C libraries rely on it), so the block is cleared
    // before the initialized data is copied in.
    {
        volatile unsigned char *z = (volatile unsigned char *)block;
        Q9_u32 n;
        for (n = 0; n < totalSize; n++)
            z[n] = 0;
    }
    if (Q9M_ApplyInitializedData(hdrAddr, block, totalSize) != 0) {
        Q9M_FreeMem(block, totalSize);
        Q9M_ModDirUnlinkByHeader(hdrAddr);
        *outError = (Q9_u16)Q9M_E_BMID;
        return 0;
    }

    desc = Q9M_ProcPoolAlloc();
    if (desc == 0) {
        Q9M_FreeMem(block, totalSize);
        Q9M_ModDirUnlinkByHeader(hdrAddr);
        *outError = (Q9_u16)Q9M_E_PRCFUL;
        return 0;
    }

    // The program runs in user mode: its stack pointer (USP) starts at spBoundary, the start
    // frame lies at the top of the system stack in the descriptor.
    blockTop = block + totalSize;
    spBoundary = blockTop - paramSize;

    for (i = 0; i < paramSize; i++)
        Q9M_SetU8(spBoundary + i, Q9M_GetU8(paramPtr + i));

    frameBase = desc + Q9M_PROCDESC_SIZE - Q9M_FAKEFRAME_SIZE;

    priority = (priorityIn != 0) ? priorityIn
             : (Q9M_GetU32(Q9_D_PROC) != 0)
                 ? (Q9_u16)Q9M_GetU8(Q9M_GetU32(Q9_D_PROC) + Q9M_PROCDESC_PRIORITY_OFF)
                 : 1U; // no running process
    entryPC = hdrAddr + execOff;
    // 1-based: pid 0 means failure.
    pid = (desc - Q9M_GetU32(Q9M_PROCPOOL_BASE_ADDR)) / Q9M_PROCDESC_SIZE + 1;

    // Registers at the first start of the child.
    Q9M_SetFrameReg(frameBase, 0, pid);        // D0.w process id
    Q9M_SetFrameReg(frameBase, 1, 0);          // D1.l group/user
    Q9M_SetFrameReg(frameBase, 2, priority);   // D2.w priority
    Q9M_SetFrameReg(frameBase, 3,
                    Q9M_GetU16(Q9M_FORK_SCRATCH_NUMPATHS));   // D3.w inherited paths
    Q9M_SetFrameReg(frameBase, 4, 0);          // D4.l undefined
    Q9M_SetFrameReg(frameBase, 5, paramSize);  // D5.l parameter size
    Q9M_SetFrameReg(frameBase, 6, totalSize);  // D6.l total memory
    Q9M_SetFrameReg(frameBase, 7, 0);          // D7.l undefined
    Q9M_SetFrameReg(frameBase, 8, 0);          // A0 undefined
    Q9M_SetFrameReg(frameBase, 9, blockTop);   // A1 top of memory
    Q9M_SetFrameReg(frameBase, 10, 0);         // A2 undefined
    Q9M_SetFrameReg(frameBase, 11, hdrAddr);   // A3 module
    Q9M_SetFrameReg(frameBase, 12, 0);         // A4 undefined
    Q9M_SetFrameReg(frameBase, 13, spBoundary); // A5 parameter start = initial A7
    Q9M_SetFrameReg(frameBase, 14, block + 0x8000UL); // A6 data + $8000 bias

    Q9M_SetU16(frameBase + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_SR_OFF, Q9M_USER_SR);
    Q9M_SetU32(frameBase + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF, entryPC);
    Q9M_SetU16(frameBase + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_FMTVEC_OFF, 0);

    Q9M_SetU8(desc + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ACTIVE);
    Q9M_SetU16(desc + Q9M_PROCDESC_ID_OFF, Q9M_ProcIdForDesc(desc));
    Q9M_SetU8(desc + Q9M_PROCDESC_PRIORITY_OFF, (Q9_u8)priority);
    Q9M_SetU32(desc + Q9M_PROCDESC_PARENT_OFF, parentDesc);
    Q9M_SetU32(desc + Q9M_PROCDESC_USER_OFF,
               parentDesc ? Q9M_GetU32(parentDesc + Q9M_PROCDESC_USER_OFF) : 0UL);

    if (parentDesc != 0) {
        // Inherit the first D3 paths like Q$Dup, with reference count; the rest stays empty
        // (a child must not release a path the parent keeps for itself).
        Q9_u32 inherit = (Q9_u32)Q9M_GetU16(Q9M_FORK_SCRATCH_NUMPATHS);
        if (inherit > Q9M_PROCDESC_PATH_COUNT)
            inherit = Q9M_PROCDESC_PATH_COUNT;
        for (i = 0; i < Q9M_PROCDESC_PATH_COUNT; i++) {
            Q9_u16 v = (i < inherit)
                     ? Q9M_GetU16(parentDesc + Q9M_PROCDESC_PATH_OFF + i * 2UL)
                     : (Q9_u16)0;
            Q9M_SetU16(desc + Q9M_PROCDESC_PATH_OFF + i * 2UL, v);
            if (v >= 3U && (v & 0x8000U) == 0U) {
                Q9_u32 pd = Q9M_GetU32(Q9M_FORK_PATHPOOL_BASE_ADDR) +
                            ((Q9_u32)v - 3UL) * Q9M_FORK_PATHDESC_SIZE;
                Q9M_SetU16(pd + Q9M_FORK_PATHDESC_REF_OFF,
                           (Q9_u16)(Q9M_GetU16(pd + Q9M_FORK_PATHDESC_REF_OFF) + 1U));
            } else if (v != 0U && (v & 0x8000U) != 0U) {
                // I/O manager path: only copied, its own count does not rise. The extra-user
                // count keeps an early close by the parent (redirection: open, fork, close)
                // from freeing it while the child still uses it.
                Q9_u32 cell = Q9M_FORK_MGRREF_ADDR + (Q9_u32)(v & 0x3FU);
                Q9_u8 r = Q9M_GetU8(cell);
                if (r < 255U)
                    Q9M_SetU8(cell, (Q9_u8)(r + 1U));
            }
        }
        // Default directories (data and execution directory); plain copy, device use counts
        // are not raised yet.
        for (i = 0; i < Q9M_PROCDESC_DIO_SIZE; i++)
            Q9M_SetU8(desc + Q9M_PROCDESC_DIO_OFF + i,
                      Q9M_GetU8(parentDesc + Q9M_PROCDESC_DIO_OFF + i));
    } else {
        // No parent: clear path table and default directories (the I/O manager searches the
        // table for the first free word; leftover data would look like open paths).
        for (i = 0; i < Q9M_PROCDESC_PATH_COUNT; i++) {
            Q9M_SetU16(desc + Q9M_PROCDESC_PATH_OFF + i * 2UL, 0);
        }
        for (i = 0; i < Q9M_PROCDESC_DIO_SIZE; i++)
            Q9M_SetU8(desc + Q9M_PROCDESC_DIO_OFF + i, 0);
    }
    Q9M_SetU32(desc + Q9M_PROCDESC_MODHDR_OFF, hdrAddr);
    Q9M_SetU32(desc + Q9M_PROCDESC_ALLOCBASE_OFF, block);
    Q9M_SetU32(desc + Q9M_PROCDESC_ALLOCSIZE_OFF, totalSize);
    Q9M_SetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF, frameBase);
    Q9M_SetU32(desc + Q9M_PROCDESC_USP_OFF, spBoundary);
    Q9M_SetU32(desc + Q9M_PROCDESC_ENTRYPC_OFF, entryPC);

    // Q$UAcct installed: the child is queued only after the accounting call.
    if (Q9M_GetU32(Q9M_UACCT_SCRATCH_DESC) == Q9M_UACCT_DEFER_REQUEST) {
        Q9M_SetU32(Q9M_UACCT_SCRATCH_DESC, desc);
        return pid;
    }
    Q9M_SchedInsert(desc);

    return pid;
}

// Q$Fork scratch cells (after the ready queue head $1240 and its $38 bytes).
#ifndef Q9M_FORK_SCRATCH_TYPELANG
#define Q9M_FORK_SCRATCH_TYPELANG   0x1278UL   // Q9_u16: D0.w in
#endif
#ifndef Q9M_FORK_SCRATCH_ADDMEM
#define Q9M_FORK_SCRATCH_ADDMEM     0x127CUL   // Q9_u32: D1.l in
#endif
#ifndef Q9M_FORK_SCRATCH_PARAMSIZE
#define Q9M_FORK_SCRATCH_PARAMSIZE  0x1280UL   // Q9_u32: D2.l in
#endif
#ifndef Q9M_FORK_SCRATCH_NUMPATHS
#define Q9M_FORK_SCRATCH_NUMPATHS   0x1284UL   // Q9_u16: D3.w in
#endif
#ifndef Q9M_FORK_SCRATCH_PRIORITY
#define Q9M_FORK_SCRATCH_PRIORITY   0x1288UL   // Q9_u16: D4.w in
#endif
#ifndef Q9M_FORK_SCRATCH_NAMEPTR
#define Q9M_FORK_SCRATCH_NAMEPTR    0x128CUL   // Q9_u32: A0 in/out
#endif
#ifndef Q9M_FORK_SCRATCH_PARAMPTR
#define Q9M_FORK_SCRATCH_PARAMPTR   0x1290UL   // Q9_u32: A1 in
#endif
#ifndef Q9M_FORK_SCRATCH_CHILDPID
#define Q9M_FORK_SCRATCH_CHILDPID   0x1294UL   // Q9_u16: D0.w out (success)
#endif
#ifndef Q9M_FORK_SCRATCH_ERRORCODE
#define Q9M_FORK_SCRATCH_ERRORCODE  0x1298UL   // Q9_u16: D1.w out (failure)
#endif
#ifndef Q9M_FORK_SCRATCH_SUCCESS
#define Q9M_FORK_SCRATCH_SUCCESS    0x129CUL   // Q9_u16: 0 = failure / 1 = success (carry)
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysForkImpl
// Description:  Bridge for Q$Fork: the assembler entry stores the registers in the scratch
//               cells and calls this function without parameters.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysForkImpl(void)
{
    Q9_u16 typeLang  = Q9M_GetU16(Q9M_FORK_SCRATCH_TYPELANG);   // word: the entry stores move.w
    Q9_u32 addMem    = Q9M_GetU32(Q9M_FORK_SCRATCH_ADDMEM);
    Q9_u32 paramSize = Q9M_GetU32(Q9M_FORK_SCRATCH_PARAMSIZE);
    Q9_u16 priority  = Q9M_GetU16(Q9M_FORK_SCRATCH_PRIORITY);   // word
    Q9_u32 namePtr   = Q9M_GetU32(Q9M_FORK_SCRATCH_NAMEPTR);
    Q9_u32 paramPtr  = Q9M_GetU32(Q9M_FORK_SCRATCH_PARAMPTR);
    Q9_u16 error = 0;
    Q9_u32 pid;

    // Deferred insertion only with an installed Q$UAcct (Q9M_ProcFork replaces the request with
    // the child descriptor).
    Q9M_SetU32(Q9M_UACCT_SCRATCH_DESC,
               Q9M_UAcctInstalled() ? Q9M_UACCT_DEFER_REQUEST : 0UL);

    pid = Q9M_ProcFork(typeLang, addMem, paramSize, namePtr, paramPtr, priority, &error);

    if (pid == 0) {
        Q9M_SetU32(Q9M_UACCT_SCRATCH_DESC, 0UL);
        Q9M_SetU16(Q9M_FORK_SCRATCH_ERRORCODE, error);
        Q9M_SetU16(Q9M_FORK_SCRATCH_SUCCESS, 0);
        return;
    }
    if (Q9M_GetU32(Q9M_UACCT_SCRATCH_DESC) == Q9M_UACCT_DEFER_REQUEST)
        Q9M_SetU32(Q9M_UACCT_SCRATCH_DESC, 0UL);   // not deferred (should not happen)

    Q9M_SetU16(Q9M_FORK_SCRATCH_CHILDPID, (Q9_u16)pid);
    Q9M_SetU16(Q9M_FORK_SCRATCH_SUCCESS, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_UAcctInstalled
// Description:  Q$UAcct ($59) is an accounting service a system extension can install with
//               Q$SSvc. Fork and chain call it just before the new process is queued (an error
//               ends the new process with that error); process end calls it before releasing
//               resources (errors ignored). The nested trap calls are in q9m68k_entry.a
//               (Q9M_UAcctFork/Chain/Exit); the parts here only touch the descriptor. Chain is
//               handled like fork on error.
// Parameter:    none
// Return:       int                              1 if a service is installed
//-------------------------------------------------------------------------------------------------
int Q9M_UAcctInstalled(void)
{
    return Q9M_GetU8(Q9M_SSVC_EXTERNAL_BASE + Q9M_UACCT_CALLCODE) != 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_UAcctRedirectToExit
// Description:  Error case: the process starts at the exit stub ("trap #0 / Q$Exit") with D1 =
//               error, so it ends through the normal exit path.
// Parameter:    Q9_u32 desc                      descriptor
//               Q9_u32 err                       error number
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_UAcctRedirectToExit(Q9_u32 desc, Q9_u32 err)
{
    Q9_u32 frame = Q9M_GetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF);
    Q9_u32 stub  = Q9M_GetU32(Q9M_UACCT_SCRATCH_STUB);

    if (frame == 0UL || stub == 0UL)
        return;
    Q9M_SetFrameReg(frame, 1UL, err & 0xFFFFUL);
    Q9M_SetU32(frame + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF, stub);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_UAcctForkFinish
// Description:  After the Q$UAcct call of Q$Fork: redirect on error, then queue the child.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_UAcctForkFinish(void)
{
    Q9_u32 desc = Q9M_GetU32(Q9M_UACCT_SCRATCH_DESC);
    Q9_u32 err  = Q9M_GetU32(Q9M_UACCT_SCRATCH_ERROR) & 0xFFFFUL;

    Q9M_SetU32(Q9M_UACCT_SCRATCH_DESC, 0UL);
    if (desc == 0UL || desc == Q9M_UACCT_DEFER_REQUEST)
        return;
    if (err != 0UL)
        Q9M_UAcctRedirectToExit(desc, err);
    Q9M_SchedInsert(desc);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_UAcctChainFinish
// Description:  After the Q$UAcct call of Q$Chain: redirect on error only (the process continues
//               directly in the new program).
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_UAcctChainFinish(void)
{
    Q9_u32 desc = Q9M_GetU32(Q9M_UACCT_SCRATCH_DESC);
    Q9_u32 err  = Q9M_GetU32(Q9M_UACCT_SCRATCH_ERROR) & 0xFFFFUL;

    Q9M_SetU32(Q9M_UACCT_SCRATCH_DESC, 0UL);
    if (desc == 0UL || desc == Q9M_UACCT_DEFER_REQUEST)
        return;
    if (err != 0UL)
        Q9M_UAcctRedirectToExit(desc, err);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysDForkImpl
// Description:  Bridge for Q$DFork (scratch cells $1EBC..$1EE4).
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysDForkImpl(void)
{
    Q9_u16 error = 0;
    Q9_u32 pid = Q9M_ProcDebugFork(
        Q9M_GetU16(0x1EBCUL), Q9M_GetU32(0x1EC0UL),
        Q9M_GetU32(0x1EC4UL), Q9M_GetU32(0x1ED0UL),
        Q9M_GetU32(0x1ED4UL), Q9M_GetU16(0x1ECCUL),
        Q9M_GetU32(0x1ED8UL), &error);

    if (pid == 0) {
        Q9M_SetU16(0x1EE0UL, error);
        Q9M_SetU16(0x1EE4UL, 0);
        return;
    }
    Q9M_SetU16(0x1EDCUL, (Q9_u16)pid);
    Q9M_SetU16(0x1EE4UL, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcDebugExec
// Description:  Q$DExec: starts a suspended debug child and parks its debugger. Budget n =
//               exactly n instructions, 0 = continuous; -1 is treated as 0 (breakpoints are not
//               patched into the code). With breakpoints the child runs single-step and stops
//               when its PC reaches one (that instruction not yet executed); a breakpoint at the
//               very first PC is not seen. The debugger's register buffer is loaded into the
//               child (D0-A6, SR, PC; not A7).
// Parameter:    Q9_u16 childPid                  child
//               Q9_u32 instructionCount          budget (D1.l)
//               Q9_u32 bpCount, bpList           breakpoints (at most 255)
//               Q9_u32 *outError                 receives the error number
// Return:       Q9_u32                           next process to run, 0 on failure
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcDebugExec(Q9_u16 childPid, Q9_u32 instructionCount,
                         Q9_u32 bpCount, Q9_u32 bpList, Q9_u32 *outError)
{
    Q9_u32 desc, parent, frame, regbuf, i;

    *outError = 0;
    desc = Q9M_ProcLookup(childPid);
    parent = Q9M_GetU32(Q9_D_PROC);
    if (desc == 0 || parent == 0 ||
        Q9M_GetU8(desc + Q9M_PROCDESC_STATE_OFF) != Q9M_PROCDESC_STATE_WAITING ||
        Q9M_GetU32(desc + Q9M_PROCDESC_DBGPAR_OFF) != parent) {
        *outError = 0x00E0UL;
        return 0;
    }
    frame = Q9M_GetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF);
    regbuf = Q9M_GetU32(desc + Q9M_PROCDESC_DBGREG_OFF);
    if (frame == 0 || regbuf == 0) {
        *outError = 0x00D2UL;
        return 0;
    }
    if (instructionCount == 0xFFFFFFFFUL)
        instructionCount = 0;
    if (bpList == 0 || bpCount > 255UL)
        bpCount = (bpList == 0) ? 0UL : 255UL;
    for (i = 0; i < 60UL; ++i)
        Q9M_SetU8(frame + i, Q9M_GetU8(regbuf + i));
    for (i = 0; i < 8UL; ++i)
        Q9M_SetU8(frame + 60UL + i, Q9M_GetU8(regbuf + 64UL + i));
    {
        Q9_u16 sr = Q9M_GetU16(frame + 60UL);
        sr = (instructionCount != 0UL || bpCount != 0UL)
           ? (Q9_u16)(sr | 0x8000U)
           : (Q9_u16)(sr & (Q9_u16)~0x8000U);
        Q9M_SetU16(frame + 60UL, sr);
    }
    Q9M_SetU32(desc + Q9M_PROCDESC_DBGINSTR_OFF, instructionCount);
    Q9M_SetU32(desc + Q9M_PROCDESC_DBGBPS_OFF, bpList);
    Q9M_SetU32(desc + Q9M_PROCDESC_DBGBPN_OFF, bpCount);
    Q9M_SetU8(parent + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_WAITING);
    Q9M_WaitQInsert(parent);
    Q9M_SetU8(desc + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ACTIVE);
    Q9M_SchedInsert(desc);
    return Q9M_SchedFirstPick();
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_DebugHwFrameSize
// Description:  Size of a hardware exception frame by its format nibble (0 = 8, 2 = 12, 9 = 20,
//               A = 32, B = 92 bytes).
// Parameter:    Q9_u16 formatWord                format/vector word
// Return:       Q9_u32                           frame size
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_DebugHwFrameSize(Q9_u16 formatWord)
{
    switch ((formatWord >> 12) & 0xFU) {
    case 0x2: return 12UL;
    case 0x9: return 20UL;
    case 0xA: return 32UL;
    case 0xB: return 92UL;
    default:  return 8UL;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_DebugSaveRegs
// Description:  Writes the stopped child's registers back to the debugger buffer (D0-A6, A7 =
//               child stack after removing the hardware frame, SR without the trace bit, PC,
//               format/vector).
// Parameter:    Q9_u32 child                     child descriptor
//               Q9_u32 frameSP                   saved register set of the child
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_DebugSaveRegs(Q9_u32 child, Q9_u32 frameSP)
{
    Q9_u32 regbuf = Q9M_GetU32(child + Q9M_PROCDESC_DBGREG_OFF);
    Q9_u32 i;
    Q9_u16 sr;

    if (regbuf == 0)
        return;
    for (i = 0; i < 60UL; ++i)
        Q9M_SetU8(regbuf + i, Q9M_GetU8(frameSP + i));
    for (i = 0; i < 8UL; ++i)
        Q9M_SetU8(regbuf + 64UL + i, Q9M_GetU8(frameSP + 60UL + i));
    sr = Q9M_GetU16(regbuf + 64UL);
    Q9M_SetU16(regbuf + 64UL, (Q9_u16)(sr & (Q9_u16)~0x8000U));
    Q9M_SetFrameReg(regbuf, 15UL,
                    Q9M_DebugUserA7(child, frameSP,
                                    frameSP + 60UL +
                                        Q9M_DebugHwFrameSize(Q9M_ReadHdrU16BE(frameSP + 66UL))));
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcDebugTrace
// Description:  Handles one trace event of the running debug child. It stops when the budget is
//               used up or the next PC is a breakpoint: register buffer updated, trace bit
//               cleared, and the Q$DExec results written to the parent's saved registers
//               (D0.l executed instructions, D1.l rest of the budget, D2.w 0 = no exception).
// Parameter:    Q9_u32 frameSP                   saved register set of the child
// Return:       Q9_u32                           debugger descriptor if stopped, else 0
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcDebugTrace(Q9_u32 frameSP)
{
    Q9_u32 child = Q9M_GetU32(Q9_D_PROC);
    Q9_u32 parent;
    Q9_u32 remaining, notRun, total, pc, n, list, i;
    int hitBp = 0;

    if (child == 0 ||
        Q9M_GetU8(child + Q9M_PROCDESC_STATE_OFF) != Q9M_PROCDESC_STATE_ACTIVE)
        return 0;
    total = Q9M_GetU32(child + Q9M_PROCDESC_DBGTOTAL_OFF) + 1UL;
    Q9M_SetU32(child + Q9M_PROCDESC_DBGTOTAL_OFF, total);
    remaining = Q9M_GetU32(child + Q9M_PROCDESC_DBGINSTR_OFF);

    // PC of the next instruction (big-endian, as the CPU writes the frame)
    pc = Q9M_ReadHdrU32BE(frameSP + 62UL);
    n = Q9M_GetU32(child + Q9M_PROCDESC_DBGBPN_OFF);
    list = Q9M_GetU32(child + Q9M_PROCDESC_DBGBPS_OFF);
    for (i = 0; list != 0 && i < n; ++i) {
        if (Q9M_ReadHdrU32BE(list + 4UL * i) == pc) {
            hitBp = 1;
            break;
        }
    }

    if (!hitBp) {
        if (remaining == 0UL)
            return 0;                          // continuous, breakpoints only
        if (remaining > 1UL) {
            Q9M_SetU32(child + Q9M_PROCDESC_DBGINSTR_OFF, remaining - 1UL);
            return 0;
        }
        notRun = 0UL;                          // budget used up exactly
    } else {
        notRun = (remaining > 0UL) ? remaining - 1UL : 0UL;
    }

    Q9M_SetU32(child + Q9M_PROCDESC_DBGINSTR_OFF, 0UL);
    Q9M_SetU16(frameSP + 60UL,
               (Q9_u16)(Q9M_GetU16(frameSP + 60UL) & (Q9_u16)~0x8000U));
    parent = Q9M_GetU32(child + Q9M_PROCDESC_DBGPAR_OFF);
    if (parent == 0 ||
        Q9M_GetU8(parent + Q9M_PROCDESC_STATE_OFF) != Q9M_PROCDESC_STATE_WAITING)
        return 0;

    Q9M_DebugSaveRegs(child, frameSP);
    Q9M_SetU8(child + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_WAITING);
    Q9M_WaitQRemove(parent);
    Q9M_SetU8(parent + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_ACTIVE);
    {
        Q9_u32 parentSP = Q9M_GetU32(parent + Q9M_PROCDESC_SAVEDSP_OFF);
        Q9M_SetFrameReg(parentSP, 0UL, total);      // D0.l executed
        Q9M_SetFrameReg(parentSP, 1UL, notRun);     // D1.l rest
        Q9M_SetFrameReg(parentSP, 2UL, 0UL);        // D2.w no exception
    }
    Q9M_SetU32(Q9_D_PROC, parent);
    return parent;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysDExecImpl
// Description:  Bridge for Q$DExec (scratch cells $1F00..$1F10, breakpoints $2544/$2548).
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysDExecImpl(void)
{
    Q9_u32 error = 0;
    Q9_u32 next = Q9M_ProcDebugExec(Q9M_GetU16(0x1F00UL),
                                    Q9M_GetU32(0x1F04UL),
                                    Q9M_GetU32(0x2544UL), Q9M_GetU32(0x2548UL), &error);
    Q9M_SetU32(0x1F08UL, next);
    Q9M_SetU32(0x1F0CUL, error);
    Q9M_SetU16(0x1F10UL, (Q9_u16)(next != 0 ? 1 : 0));
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcAllPrc
// Description:  Q$AllPrc (callcode $4B): allocates and clears a process descriptor (no MMU image
//               in this kernel). The state is set to waiting: a slot only counts as allocated
//               with a known state; Q$AProc makes it runnable.
// Parameter:    Q9_u32 *outDesc                  receives the descriptor (A2)
//               Q9_u16 *outError                 receives $E5 if the pool is empty
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcAllPrc(Q9_u32 *outDesc, Q9_u16 *outError)
{
    Q9_u32 desc;
    Q9_u32 i;

    *outError = 0;
    *outDesc = 0;

    desc = Q9M_ProcPoolAlloc();
    if (desc == 0) {
        *outError = (Q9_u16)Q9M_E_PRCFUL;
        return 0;
    }

    for (i = 0; i < Q9M_PROCDESC_SIZE; ++i)
        Q9M_SetU8(desc + i, 0);
    Q9M_ProcStackGuardSet(desc);

    Q9M_SetU8(desc + Q9M_PROCDESC_STATE_OFF, Q9M_PROCDESC_STATE_WAITING);
    Q9M_SetU16(desc + Q9M_PROCDESC_ID_OFF, Q9M_ProcIdForDesc(desc));

    *outDesc = desc;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcDelPrc
// Description:  Q$DelPrc (callcode $4C): returns only the descriptor; the caller must have
//               released memory and paths before. Parent, module and state are cleared first
//               (a free slot has parent 0 for the pool scan of q9m68k_procend.c).
// Parameter:    Q9_u16 pid                       process id (D0.w)
//               Q9_u16 *outError                 receives $E0 for an unknown id
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcDelPrc(Q9_u16 pid, Q9_u16 *outError)
{
    Q9_u32 desc = Q9M_ProcLookup(pid);

    *outError = 0;

    if (desc == 0) {
        *outError = (Q9_u16)Q9M_E_PRCID;
        return 0;
    }

    Q9M_SetU32(desc + Q9M_PROCDESC_PARENT_OFF, 0);
    Q9M_SetU32(desc + Q9M_PROCDESC_MODHDR_OFF, 0);
    Q9M_SetU8(desc + Q9M_PROCDESC_STATE_OFF, 0);
    Q9M_ProcPoolAbortAlloc(desc);   // slot back to the free list
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysAllPrcImpl / Q9M_SysDelPrcImpl
// Description:  Bridges for Q$AllPrc and Q$DelPrc.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysAllPrcImpl(void)
{
    Q9_u32 desc = 0;
    Q9_u16 err = 0;

    if (Q9M_ProcAllPrc(&desc, &err)) {
        Q9M_SetU32(Q9M_ALLPRC_SCRATCH_DESC, desc);
        Q9M_SetU32(Q9M_ALLPRC_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_ALLPRC_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_ALLPRC_SCRATCH_SUCCESS, 0UL);
    }
}

void Q9M_SysDelPrcImpl(void)
{
    Q9_u16 err = 0;

    if (Q9M_ProcDelPrc((Q9_u16)Q9M_GetU32(Q9M_DELPRC_SCRATCH_PID), &err)) {
        Q9M_SetU32(Q9M_DELPRC_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_DELPRC_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_DELPRC_SCRATCH_SUCCESS, 0UL);
    }
}
