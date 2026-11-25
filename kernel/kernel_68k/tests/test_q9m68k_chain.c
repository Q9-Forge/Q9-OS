//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_chain.c
//
// Description:  Host test of Q$Chain (q9m68k_chain.c), mainly the ORDER: nothing is released on
//               failure, and the old memory block is freed only in the second step. Module
//               directory and allocator are counting stubs.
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

#include <stdio.h>
#include <string.h>

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

static unsigned char g_cells[0x400];
#define CELL(off) ((unsigned long)(g_cells + (off)))

#define Q9_D_PROC                  CELL(0x000)
#define Q9M_CHAIN_SCRATCH_TYPELANG CELL(0x020)
#define Q9M_CHAIN_SCRATCH_ADDMEM   CELL(0x040)
#define Q9M_CHAIN_SCRATCH_PARAMSZ  CELL(0x060)
#define Q9M_CHAIN_SCRATCH_NUMPATHS CELL(0x080)
#define Q9M_CHAIN_SCRATCH_PRIORITY CELL(0x0A0)
#define Q9M_CHAIN_SCRATCH_NAME     CELL(0x0C0)
#define Q9M_CHAIN_SCRATCH_PARAM    CELL(0x0E0)
#define Q9M_CHAIN_SCRATCH_ERROR    CELL(0x100)
#define Q9M_CHAIN_SCRATCH_OK       CELL(0x120)
#define Q9M_CHAIN_SCRATCH_OLDBLOCK CELL(0x140)
#define Q9M_CHAIN_SCRATCH_OLDSIZE  CELL(0x160)
#define Q9M_CHAIN_SCRATCH_OLDMOD   CELL(0x180)

// Descriptor offsets widened for the test (Q9_u32 has 8 bytes here).
#define Q9M_PROCDESC_SAVEDSP_OFF   0x08UL
#define Q9M_PROCDESC_PRIORITY_OFF  0x18UL
#define Q9M_PROCDESC_SIGNAL_OFF    0x20UL
#define Q9M_PROCDESC_SIGVEC_OFF    0x28UL
#define Q9M_PROCDESC_SIGDAT_OFF    0x30UL
#define Q9M_PROCDESC_MODHDR_OFF    0x38UL
#define Q9M_PROCDESC_ALLOCBASE_OFF 0x40UL
#define Q9M_PROCDESC_ALLOCSIZE_OFF 0x48UL
#define Q9M_PROCDESC_ENTRYPC_OFF   0x50UL
#define Q9M_PROCDESC_PATH_OFF      0x60UL

// Counting stubs
static unsigned char g_module[64];  // "new" module
static unsigned char g_oldModule[64];  // old primary module
static unsigned char g_newBlock[512];
static int g_linkFails, g_allocFails;
static int g_linkCalls, g_unlinkCalls, g_allocCalls, g_freeCalls;
static unsigned long g_unlinkLast, g_freeLastAddr, g_freeLastSize;
static unsigned long g_appliedTo;

#define MODULE    ((Q9_u32)(unsigned long)g_module)
#define OLDMODULE ((Q9_u32)(unsigned long)g_oldModule)
#define NEWBLOCK  ((Q9_u32)(unsigned long)g_newBlock)
#define OLDBLOCK  0x99000000UL  // never dereferenced
#define OLDSIZE   0x400UL

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirLinkByName
// Description:  Stub: counts links, can fail.
// Parameter:    Q9_u16 typeLang
//               const char *name
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ModDirLinkByName(Q9_u16 typeLang, const char *name)
{
    (void)typeLang; (void)name;
    g_linkCalls++;
    return g_linkFails ? 0UL : MODULE;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirUnlinkByHeader
// Description:  Stub: counts unlinks.
// Parameter:    Q9_u32 hdrAddr
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_ModDirUnlinkByHeader(Q9_u32 hdrAddr)
{
    g_unlinkCalls++;
    g_unlinkLast = hdrAddr;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AllocMem
// Description:  Stub: counts allocations, can fail.
// Parameter:    Q9_u32 size
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_AllocMem(Q9_u32 size)
{
    (void)size;
    g_allocCalls++;
    return g_allocFails ? 0UL : NEWBLOCK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_FreeMem
// Description:  Stub: counts frees and records the arguments.
// Parameter:    Q9_u32 addr
//               Q9_u32 size
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_FreeMem(Q9_u32 addr, Q9_u32 size)
{
    g_freeCalls++;
    g_freeLastAddr = addr;
    g_freeLastSize = size;
}

// Trap release lives in q9m68k_traplink.c (tested there).
static int g_trapReleaseCalls;
void Q9M_ProcTrapReleaseAll(Q9_u32 proc) { (void)proc; g_trapReleaseCalls++; }

static Q9_u32 g_applyResult = 0;  // stub result (0 = success)
static Q9_u32 g_applyBlockSize = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ApplyInitializedData
// Description:  Stub: records the block, returns the preset result.
// Parameter:    Q9_u32 hdrAddr
//               Q9_u32 block
//               Q9_u32 blockSize
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ApplyInitializedData(Q9_u32 hdrAddr, Q9_u32 block, Q9_u32 blockSize)
{
    (void)hdrAddr;
    g_appliedTo = block;
    g_applyBlockSize = blockSize;
    return g_applyResult;
}

// Module header fields of the stub module: data 0x40, stack 0x80, entry 0x10, at the REAL
// offsets of q9m68k_firstproc.c (a test that shares guessed offsets with the code checks
// nothing).
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ReadHdrU32BE
// Description:  Stub: returns the header fields of the stub module.
// Parameter:    Q9_u32 addr
// Return:       Q9_u32
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ReadHdrU32BE(Q9_u32 addr)
{
    Q9_u32 off = addr - MODULE;
    if (off == 0x38UL) return 0x40UL;  // module memory size
    if (off == 0x3CUL) return 0x80UL;  // module stack size
    if (off == 0x30UL) return 0x10UL;  // module exec offset
    return 0UL;
}

static unsigned long g_frameRegs[16];
static unsigned long g_frameBase;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SetFrameReg
// Description:  Stub: records the frame registers.
// Parameter:    Q9_u32 frameBase
//               Q9_u32 index
//               Q9_u32 value
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SetFrameReg(Q9_u32 frameBase, Q9_u32 index, Q9_u32 value)
{
    g_frameBase = frameBase;
    if (index < 16) g_frameRegs[index] = value;
}

Q9_u16 Q9M_ProcIdForDesc(Q9_u32 desc) { (void)desc; return 7; }

// Q9M_AlarmCleanupProcess (q9m68k_alarm.c) is called by Q9M_SysChainReleaseImpl; its logic
// is tested in test_q9m68k_alarm.c, here a counting stub.
static int g_alarmCleanupCalls;
void Q9M_AlarmCleanupProcess(Q9_u32 desc) { (void)desc; g_alarmCleanupCalls++; }

#include "q9m68k_chain.c"

static int failures;
static unsigned char g_desc[256];
#define DESC ((Q9_u32)(unsigned long)g_desc)

//-------------------------------------------------------------------------------------------------
// Function:     check
// Description:  Compares a result with the expected value and counts failures.
// Parameter:    const char *label
//               Q9_u32 got
//               Q9_u32 want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void check(const char *label, Q9_u32 got, Q9_u32 want)
{
    if (got == want) {
        printf("[OK]   %-62s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-62s = %lu (expected %lu)\n", label,
               (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     reset
// Description:  Sets up a running process with old program and old memory.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void reset(void)
{
    memset(g_cells, 0, sizeof g_cells);
    memset(g_desc, 0, sizeof g_desc);
    memset(g_newBlock, 0, sizeof g_newBlock);
    memset(g_frameRegs, 0, sizeof g_frameRegs);
    g_linkFails = g_allocFails = 0;
    g_linkCalls = g_unlinkCalls = g_allocCalls = g_freeCalls = 0;
    g_unlinkLast = g_freeLastAddr = g_freeLastSize = 0; g_appliedTo = 0; g_applyResult = 0; g_applyBlockSize = 0;

    // A running process with old program and old memory.
    Q9M_SetU32(Q9_D_PROC, DESC);
    Q9M_SetU32(DESC + Q9M_PROCDESC_MODHDR_OFF, OLDMODULE);
    Q9M_SetU32(DESC + Q9M_PROCDESC_ALLOCBASE_OFF, OLDBLOCK);
    Q9M_SetU32(DESC + Q9M_PROCDESC_ALLOCSIZE_OFF, OLDSIZE);
    Q9M_SetU8(DESC + Q9M_PROCDESC_PRIORITY_OFF, 42);
    // A pending signal and an intercept of the old program.
    Q9M_SetU16(DESC + Q9M_PROCDESC_SIGNAL_OFF, 3);
    Q9M_SetU32(DESC + Q9M_PROCDESC_SIGVEC_OFF, 0xCAFEUL);
    Q9M_SetU32(DESC + Q9M_PROCDESC_SIGDAT_OFF, 0xBEEFUL);
    // An open path: it must survive the chain.
    Q9M_SetU16(DESC + Q9M_PROCDESC_PATH_OFF, 5);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    Q9_u16 err;

    printf("== Q$Chain ==\n");

    // Success
    reset();
    err = 0;
    check("the build succeeds",
          (Q9_u32)Q9M_ProcChain(1, 0, 0, 0, 0, 0, 0, &err), 1);
    check("the new module was linked", (Q9_u32)g_linkCalls, 1);
    check("memory was requested", (Q9_u32)g_allocCalls, 1);
    check("and the initialized data placed there", g_appliedTo, NEWBLOCK);
    check("the descriptor points to the new module",
          Q9M_GetU32(DESC + Q9M_PROCDESC_MODHDR_OFF), MODULE);
    check("and to the new memory",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ALLOCBASE_OFF), NEWBLOCK);
    check("with the size from the new module header",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ALLOCSIZE_OFF), 0x40 + 0x80);

    // The point of the order: the OLD is still there.
    check("the old module is NOT released yet", (Q9_u32)g_unlinkCalls, 0);
    check("nor the old memory", (Q9_u32)g_freeCalls, 0);
    check("both are ready for the second step",
          Q9M_GetU32(Q9M_CHAIN_SCRATCH_OLDBLOCK), OLDBLOCK);
    check("with size", Q9M_GetU32(Q9M_CHAIN_SCRATCH_OLDSIZE), OLDSIZE);
    check("and old module", Q9M_GetU32(Q9M_CHAIN_SCRATCH_OLDMOD), OLDMODULE);

    // Intercepts and pending signals are cleared: they belonged to the old program.
    check("a pending signal is cleared",
          (Q9_u32)Q9M_GetU16(DESC + Q9M_PROCDESC_SIGNAL_OFF), 0);
    check("the intercept vector too",
          Q9M_GetU32(DESC + Q9M_PROCDESC_SIGVEC_OFF), 0);
    check("and its data pointer", Q9M_GetU32(DESC + Q9M_PROCDESC_SIGDAT_OFF), 0);

    // Open paths stay: that is what Q$Chain is for.
    check("an open path survives the chain",
          (Q9_u32)Q9M_GetU16(DESC + Q9M_PROCDESC_PATH_OFF), 5);

    // The process id stays: it is the same process.
    check("the new program sees the same process id", g_frameRegs[0], 7);
    check("and the entry of the new module",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ENTRYPC_OFF), MODULE + 0x10);
    check("A3 points to the new primary module", g_frameRegs[11], MODULE);
    check("the priority stays if none is given",
          (Q9_u32)Q9M_GetU8(DESC + Q9M_PROCDESC_PRIORITY_OFF), 42);

    // The second step cleans up
    Q9M_SysChainReleaseImpl();
    check("now the old module is released", (Q9_u32)g_unlinkCalls, 1);
    check("the right one", g_unlinkLast, OLDMODULE);
    check("the old memory too", (Q9_u32)g_freeCalls, 1);
    check("with the right address", g_freeLastAddr, OLDBLOCK);
    check("and the right size", g_freeLastSize, OLDSIZE);
    check("the cells are empty afterwards",
          Q9M_GetU32(Q9M_CHAIN_SCRATCH_OLDBLOCK), 0);

    // A second call must not free again.
    Q9M_SysChainReleaseImpl();
    check("a second call frees nothing twice", (Q9_u32)g_freeCalls, 1);

    // Failures: the caller MUST stay intact
    reset();
    g_linkFails = 1;
    err = 0;
    check("an unknown module makes the chain fail",
          (Q9_u32)Q9M_ProcChain(1, 0, 0, 0, 0, 0, 0, &err), 0);
    check("with $DD (not found)", (Q9_u32)err, 0xDD);
    check("no memory was requested", (Q9_u32)g_allocCalls, 0);
    check("nothing was released", (Q9_u32)g_freeCalls, 0);
    check("the process keeps its old module",
          Q9M_GetU32(DESC + Q9M_PROCDESC_MODHDR_OFF), OLDMODULE);
    check("and its old memory",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ALLOCBASE_OFF), OLDBLOCK);
    check("its pending signal stays untouched",
          (Q9_u32)Q9M_GetU16(DESC + Q9M_PROCDESC_SIGNAL_OFF), 3);

    reset();
    g_allocFails = 1;
    err = 0;
    check("missing memory makes the chain fail",
          (Q9_u32)Q9M_ProcChain(1, 0, 0, 0, 0, 0, 0, &err), 0);
    check("with $CF (memory full)", (Q9_u32)err, 0xCF);
    // The freshly linked module must be released, else its link count stays too high.
    check("the newly linked module is given back", (Q9_u32)g_unlinkCalls, 1);
    check("the NEW one, not the old", g_unlinkLast, MODULE);
    check("the process keeps its old module",
          Q9M_GetU32(DESC + Q9M_PROCDESC_MODHDR_OFF), OLDMODULE);
    check("and its old memory",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ALLOCBASE_OFF), OLDBLOCK);

    // Invalid initialized data of the new program: same undo as missing memory.
    reset();
    g_applyResult = 0xCD;
    err = 0;
    check("invalid initialized data makes the chain fail",
          (Q9_u32)Q9M_ProcChain(1, 0, 0, 0, 0, 0, 0, &err), 0);
    check("with $CD (bad module)", (Q9_u32)err, 0xCD);
    check("the block size was passed to the check", (Q9_u32)(g_applyBlockSize != 0), 1);
    check("the newly linked module is given back", (Q9_u32)g_unlinkCalls, 1);
    check("the new block is freed", (Q9_u32)g_freeCalls, 1);
    check("exactly this block", g_freeLastAddr, NEWBLOCK);
    check("the process keeps its old module",
          Q9M_GetU32(DESC + Q9M_PROCDESC_MODHDR_OFF), OLDMODULE);
    check("and its old memory",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ALLOCBASE_OFF), OLDBLOCK);

    reset();
    Q9M_SetU32(Q9_D_PROC, 0);
    err = 0;
    check("without a running process it is refused",
          (Q9_u32)Q9M_ProcChain(1, 0, 0, 0, 0, 0, 0, &err), 0);
    check("with $D2", (Q9_u32)err, 0xD2);

    // Parameters and priority
    reset();
    {
        static unsigned char params[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
        err = 0;
        Q9M_ProcChain(1, 0, 8, 0, (Q9_u32)(unsigned long)params, 9, 3, &err);
        // On this host Q9_u32 has 8 bytes, so the three writes to the exception frame reach into
        // the first parameter bytes (on the target the frame ends at the parameter border); the
        // bytes BEHIND are checked.
        check("the parameters land at the top of the block",
              (Q9_u32)g_newBlock[0x40 + 0x80 + 3], 4);
        check("complete up to the last byte",
              (Q9_u32)g_newBlock[0x40 + 0x80 + 7], 8);
        check("D5 names their size", g_frameRegs[5], 8);
        check("a given priority wins",
              (Q9_u32)Q9M_GetU8(DESC + Q9M_PROCDESC_PRIORITY_OFF), 9);
        check("D3 passes the path count on", g_frameRegs[3], 3);
    }

    // Extra memory is added.
    reset();
    err = 0;
    Q9M_ProcChain(1, 0x100, 0, 0, 0, 0, 0, &err);
    check("extra memory is added",
          Q9M_GetU32(DESC + Q9M_PROCDESC_ALLOCSIZE_OFF), 0x40 + 0x80 + 0x100);

    // The bridge
    reset();
    Q9M_SetU32(Q9M_CHAIN_SCRATCH_TYPELANG, 1);
    Q9M_SysChainImpl();
    check("bridge reports success", Q9M_GetU32(Q9M_CHAIN_SCRATCH_OK), 1);

    reset();
    g_linkFails = 1;
    Q9M_SetU32(Q9M_CHAIN_SCRATCH_TYPELANG, 1);
    Q9M_SysChainImpl();
    check("bridge reports the failure", Q9M_GetU32(Q9M_CHAIN_SCRATCH_OK), 0);
    check("with error $DD", Q9M_GetU32(Q9M_CHAIN_SCRATCH_ERROR), 0xDD);

    printf("\n%s\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED");
    return failures ? 1 : 0;
}
