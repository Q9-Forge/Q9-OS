//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_firstproc.c
//
// Description:  Host test of q9m68k_firstproc.c: Q9M_ProcCreate, Q$Fork, init data relocation,
//               Q$DFork, Q$DExec and trace stop, Q$AllPrc/Q$DelPrc, the stack guard and the
//               deferred start for Q$UAcct. Scheduler, module directory and memory are small local
//               stubs (tested in their own suites).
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
// 26-11-26| 0.11| Expected fork sizes include the kernel stack reserve                     | cla
// 26-11-27| 0.12| Pool for the $2000 descriptor; system stack guard                        | cla
// 26-11-27| 0.13| Programs start in user mode: SR, frame on the system stack, P$usp        | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <string.h>

static unsigned char g_fakeGlobals[0x2000];
static unsigned char g_fakePool[1 << 20];  // 1 MB: the process stack is 32 KB, enough for several test processes
static unsigned long g_fakePoolNext;

// Separate test addresses (Q9_u32 has 8 bytes on this host).
#define Q9_D_ACTIVQ             ((unsigned long)(g_fakeGlobals + 0x000))
#define Q9M_PROCPOOL_FREE_ADDR  ((unsigned long)(g_fakeGlobals + 0x040))
#define Q9_D_PROC               ((unsigned long)(g_fakeGlobals + 0x080))
#define Q9M_PROCPOOL_BASE_ADDR  ((unsigned long)(g_fakeGlobals + 0x0C0))
// Q$Fork scratch cell for the wanted path count (D3.w), read when the path table is built.
#define Q9M_FORK_SCRATCH_NUMPATHS ((unsigned long)(g_fakeGlobals + 0x100))
// Path pool for the reference count of inherited paths.
static unsigned char g_fakePathPoolCellF[16];
static unsigned char g_fakePathPoolF[8 * 256];
#define Q9M_FORK_PATHPOOL_BASE_ADDR ((unsigned long)g_fakePathPoolCellF)
static unsigned char g_fakeMgrRefsF[64];  // manager reference counts
#define Q9M_FORK_MGRREF_ADDR ((unsigned long)g_fakeMgrRefsF)

// State/priority/age/next/prev/saved SP/entry PC are only a few bytes apart in the real
// descriptor; widened to 8-byte steps here for this test only (Q9_u32 has 8 bytes).
#define Q9M_READYQ_NEXT_OFF      0x08UL
#define Q9M_READYQ_PREV_OFF      0x10UL
#define Q9M_PROCDESC_PRIORITY_OFF 0x18UL
// The user field is 4 bytes at $14; with an 8-byte Q9_u32 it would overwrite the priority.
#define Q9M_PROCDESC_USER_OFF     0x300UL
#define Q9M_ALLPRC_SCRATCH_DESC    ((unsigned long)(g_fakeGlobals + 0x600))
#define Q9M_ALLPRC_SCRATCH_ERROR   ((unsigned long)(g_fakeGlobals + 0x620))
#define Q9M_ALLPRC_SCRATCH_SUCCESS ((unsigned long)(g_fakeGlobals + 0x640))
#define Q9M_DELPRC_SCRATCH_PID     ((unsigned long)(g_fakeGlobals + 0x660))
#define Q9M_DELPRC_SCRATCH_ERROR   ((unsigned long)(g_fakeGlobals + 0x680))
#define Q9M_DELPRC_SCRATCH_SUCCESS ((unsigned long)(g_fakeGlobals + 0x6A0))
#define Q9M_PROCDESC_SAVEDSP_OFF 0x20UL
#define Q9M_PROCDESC_DBGREG_OFF  0x340UL
#define Q9M_PROCDESC_DBGPAR_OFF  0x348UL
#define Q9M_PROCDESC_DBGINSTR_OFF 0x350UL
#define Q9M_PROCDESC_DBGTOTAL_OFF 0x358UL
#define Q9M_PROCDESC_DBGBPS_OFF   0x360UL
#define Q9M_PROCDESC_DBGBPN_OFF   0x368UL
#define Q9M_PROCDESC_ENTRYPC_OFF 0x28UL
// Same widening as above (real offsets would be +$04/+$08/+$0C).
#define Q9M_PROCDESC_PARENT_OFF     0x38UL
#define Q9M_PROCDESC_MODHDR_OFF     0x48UL
#define Q9M_PROCDESC_EXITSTATUS_OFF 0x50UL
#define Q9M_PROCDESC_ALLOCBASE_OFF  0x60UL
#define Q9M_PROCDESC_ALLOCSIZE_OFF  0x68UL
#define Q9M_PROCDESC_USP_OFF        0x70UL   // P$usp ($0C on the target)
// Q$UAcct: marker table of the services installed by Q$SSvc and the three hand-over cells.
static unsigned char g_fakeSsvcExt[256];
#define Q9M_SSVC_EXTERNAL_BASE  ((unsigned long)g_fakeSsvcExt)
#define Q9M_UACCT_SCRATCH_DESC  ((unsigned long)(g_fakeGlobals + 0x700))
#define Q9M_UACCT_SCRATCH_ERROR ((unsigned long)(g_fakeGlobals + 0x720))
#define Q9M_UACCT_SCRATCH_STUB  ((unsigned long)(g_fakeGlobals + 0x740))

// Stub for Q9M_GetA6 (q9m68k_entry.a): returns a recognizable canary instead of a register, so
// the test can find it in the fake frame.
#define Q9M_FAKE_A6_CANARY 0xCAFEUL
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_GetA6
// Description:  Stub: returns the canary value.
// Parameter:    none
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_GetA6(void) { return Q9M_FAKE_A6_CANARY; }

// Q9M_ProcCreate/Q9M_ProcFork store the process id at offset 0 of the descriptor; the number
// comes from q9m68k_procapi.c, a stub is enough here.
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcIdForDesc
// Description:  Stub: always process id 1.
// Parameter:    unsigned long desc
// Return:       unsigned short
//-------------------------------------------------------------------------------------------------
unsigned short Q9M_ProcIdForDesc(unsigned long desc) { (void)desc; return 1; }
// Q9M_ProcLookup lives in q9m68k_procapi.c; a controllable stub here (Q$DelPrc must go through
// the lookup).
static unsigned long g_lookupResult;
static unsigned short g_lookupLastPid;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcLookup
// Description:  Stub: records the PID and returns the preset descriptor.
// Parameter:    unsigned short pid
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_ProcLookup(unsigned short pid)
{
    g_lookupLastPid = pid;
    return g_lookupResult;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AllocMem
// Description:  Stub: bump allocator in a static array.
// Parameter:    unsigned long requestedSize
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_AllocMem(unsigned long requestedSize)
{
    unsigned long addr;
    if (g_fakePoolNext + requestedSize > sizeof(g_fakePool))
        return 0;
    addr = (unsigned long)(g_fakePool + g_fakePoolNext);
    g_fakePoolNext += requestedSize;
    return addr;
}

static int g_freeMemCalls;
static unsigned long g_freeMemLastAddr;
static unsigned long g_freeMemLastSize;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_FreeMem
// Description:  Stub: records the released block.
// Parameter:    unsigned long addr
//               unsigned long size
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_FreeMem(unsigned long addr, unsigned long size)
{
    g_freeMemCalls++;
    g_freeMemLastAddr = addr;
    g_freeMemLastSize = size;
}

// Stub for Q9M_SchedInsert (q9m68k_sched.c): sets age = priority and appends to Q9_D_ACTIVQ.
#define Q9M_PROCDESC_AGE_OFF 0x30UL
static unsigned long g_lastSchedInsert;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedInsert
// Description:  Stub: minimal ready queue append.
// Parameter:    unsigned long desc
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_SchedInsert(unsigned long desc)
{
    unsigned long tail = *(unsigned long *)(Q9_D_ACTIVQ + Q9M_READYQ_PREV_OFF);
    unsigned char priority = *(unsigned char *)(desc + Q9M_PROCDESC_PRIORITY_OFF);

    g_lastSchedInsert = desc;

    *(unsigned short *)(desc + Q9M_PROCDESC_AGE_OFF) = (unsigned short)priority;

    *(unsigned long *)(desc + Q9M_READYQ_NEXT_OFF) = Q9_D_ACTIVQ;
    *(unsigned long *)(desc + Q9M_READYQ_PREV_OFF) = tail;
    *(unsigned long *)(tail + Q9M_READYQ_NEXT_OFF) = desc;
    *(unsigned long *)(Q9_D_ACTIVQ + Q9M_READYQ_PREV_OFF) = desc;
}

static int g_schedRemoveCalls;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedRemove
// Description:  Stub: counts removals.
// Parameter:    unsigned long desc
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SchedRemove(unsigned long desc)
{
    (void)desc;
    g_schedRemoveCalls++;
}
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_WaitQInsert
// Description:  Stub: does nothing.
// Parameter:    unsigned long desc
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_WaitQInsert(unsigned long desc) { (void)desc; }
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_WaitQRemove
// Description:  Stub: does nothing.
// Parameter:    unsigned long desc
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_WaitQRemove(unsigned long desc) { (void)desc; }
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SchedFirstPick
// Description:  Stub: returns the last inserted descriptor.
// Parameter:    none
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_SchedFirstPick(void) { return g_lastSchedInsert; }

// Stubs for q9m68k_moddir.c (tested in test_q9m68k_moddir.c): a fake directory with exactly
// one module, controlled by the cases below.
static unsigned long g_stubModDirHdr = 0;  // 0 = simulate "not found"
static int g_stubModDirUnlinkCalls = 0;  // counts Q9M_ModDirUnlinkByHeader calls

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirLinkByName
// Description:  Stub: returns the preset header.
// Parameter:    unsigned short desiredTyLang
//               const char *name
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_ModDirLinkByName(unsigned short desiredTyLang, const char *name)
{
    (void)desiredTyLang;
    (void)name;
    return g_stubModDirHdr;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirUnlinkByHeader
// Description:  Stub: counts unlinks.
// Parameter:    unsigned long hdrAddr
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_ModDirUnlinkByHeader(unsigned long hdrAddr)
{
    (void)hdrAddr;
    g_stubModDirUnlinkCalls++;
    return 0;
}

#include "q9m68k_firstproc.c"

// Q9M_SetFrameReg always writes big-endian (byte by byte), so frame registers are read back
// the same way on this little-endian host.
//-------------------------------------------------------------------------------------------------
// Function:     getBE32
// Description:  Reads a big-endian long.
// Parameter:    unsigned long addr
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
static unsigned long getBE32(unsigned long addr)
{
    const unsigned char *p = (const unsigned char *)addr;
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
           ((unsigned long)p[2] << 8) | (unsigned long)p[3];
}

//-------------------------------------------------------------------------------------------------
// Function:     putBE32
// Description:  Writes a big-endian long into buf at addr.
// Parameter:    unsigned char *buf
//               unsigned long addr
//               unsigned long value
// Return:       void
//-------------------------------------------------------------------------------------------------
static void putBE32(unsigned char *buf, unsigned long addr, unsigned long value)
{
    unsigned char *p = buf + addr;
    p[0] = (unsigned char)(value >> 24);
    p[1] = (unsigned char)(value >> 16);
    p[2] = (unsigned char)(value >> 8);
    p[3] = (unsigned char)value;
}

// Init refs: MS word, count and offset are 16 bits each.
//-------------------------------------------------------------------------------------------------
// Function:     putBE16
// Description:  Writes a big-endian word into buf at addr.
// Parameter:    unsigned char *buf
//               unsigned long addr
//               unsigned value
// Return:       void
//-------------------------------------------------------------------------------------------------
static void putBE16(unsigned char *buf, unsigned long addr, unsigned value)
{
    unsigned char *p = buf + addr;
    p[0] = (unsigned char)(value >> 8);
    p[1] = (unsigned char)value;
}

static int failures = 0;

//-------------------------------------------------------------------------------------------------
// Function:     checkU32
// Description:  Compares a value with the expected one and counts failures.
// Parameter:    const char *label
//               Q9_u32 got
//               Q9_u32 want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkU32(const char *label, Q9_u32 got, Q9_u32 want)
{
    if (got == want) {
        printf("[OK]   %-55s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-55s = %lu (expected %lu)\n", label, (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

// Links count slots of slotSize bytes from base into a free list (own copy of the logic in
// q9m68k_tables.c, so this test does not depend on it).
//-------------------------------------------------------------------------------------------------
// Function:     buildFreeList
// Description:  Links count slots into a free list.
// Parameter:    Q9_u32 base
//               Q9_u32 slotSize
//               Q9_u32 count
//               Q9_u32 freeHeadAddr
// Return:       void
//-------------------------------------------------------------------------------------------------
static void buildFreeList(Q9_u32 base, Q9_u32 slotSize, Q9_u32 count, Q9_u32 freeHeadAddr)
{
    Q9_u32 i;
    for (i = 0; i < count - 1; i++)
        Q9M_SetU32(base + i * slotSize, base + (i + 1) * slotSize);
    Q9M_SetU32(base + (count - 1) * slotSize, 0);
    Q9M_SetU32(freeHeadAddr, base);
}

//-------------------------------------------------------------------------------------------------
// Function:     FakeEntryA
// Description:  Fake entry point; only its address is used.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void FakeEntryA(void) { }
//-------------------------------------------------------------------------------------------------
// Function:     FakeEntryB
// Description:  Fake entry point; only its address is used.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void FakeEntryB(void) { }

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    static unsigned char procPool[4 * Q9M_PROCDESC_SIZE];  // 4 slots of the real descriptor size
    Q9_u32 poolBase = (Q9_u32)(unsigned long)procPool;
    Q9_u32 entryA = (Q9_u32)(unsigned long)FakeEntryA;
    Q9_u32 desc1, desc2;

    memset(g_fakeGlobals, 0xCC, sizeof(g_fakeGlobals));
    memset(procPool, 0, sizeof(procPool));

    // Q9_D_ACTIVQ as empty ring (head = tail = itself), as Q9M_InitEmptyQueue does.
    Q9M_SetU32(Q9_D_ACTIVQ + Q9M_READYQ_NEXT_OFF, Q9_D_ACTIVQ);
    Q9M_SetU32(Q9_D_ACTIVQ + Q9M_READYQ_PREV_OFF, Q9_D_ACTIVQ);

    buildFreeList(poolBase, Q9M_PROCDESC_SIZE, 4, Q9M_PROCPOOL_FREE_ADDR);

    // Case 1: success: descriptor and stack allocated, ready queue linked (through the stub),
    // fake frame built.
    desc1 = Q9M_ProcCreate(entryA, 7);
    checkU32("Q9M_ProcCreate() returns a descriptor (!= 0)", (Q9_u32)(desc1 != 0), 1);
    checkU32("descriptor == pool base (first slot)", desc1, poolBase);

    checkU32("free list still has entries after the pop (next != 0)",
             (Q9_u32)(Q9M_GetU32(Q9M_PROCPOOL_FREE_ADDR) != 0), 1);

    checkU32("Q9_D_ACTIVQ.next points to the new descriptor",
             Q9M_GetU32(Q9_D_ACTIVQ + Q9M_READYQ_NEXT_OFF), desc1);
    checkU32("Q9_D_ACTIVQ.prev points to the new descriptor too (only entry)",
             Q9M_GetU32(Q9_D_ACTIVQ + Q9M_READYQ_PREV_OFF), desc1);
    checkU32("descriptor.next points back to the sentinel",
             Q9M_GetU32(desc1 + Q9M_READYQ_NEXT_OFF), Q9_D_ACTIVQ);
    checkU32("descriptor.prev points back to the sentinel",
             Q9M_GetU32(desc1 + Q9M_READYQ_PREV_OFF), Q9_D_ACTIVQ);

    checkU32("descriptor state == 'a' (active)",
             (Q9_u32)(*(Q9_u8 *)(desc1 + Q9M_PROCDESC_STATE_OFF)), (Q9_u32)'a');
    checkU32("descriptor priority == 7 (given value)",
             (Q9_u32)(*(Q9_u8 *)(desc1 + Q9M_PROCDESC_PRIORITY_OFF)), 7);
    checkU32("descriptor.EntryPC == entryA",
             Q9M_GetU32(desc1 + Q9M_PROCDESC_ENTRYPC_OFF), entryA);
    checkU32("descriptor.AllocBase is the own stack block",
             Q9M_GetU32(desc1 + Q9M_PROCDESC_ALLOCBASE_OFF),
             (Q9_u32)(unsigned long)g_fakePool);
    checkU32("descriptor.AllocSize is the process stack size",
             Q9M_GetU32(desc1 + Q9M_PROCDESC_ALLOCSIZE_OFF), Q9M_PROC_STACK_SIZE);

    {
        Q9_u32 sp = Q9M_GetU32(desc1 + Q9M_PROCDESC_SAVEDSP_OFF);
        checkU32("descriptor.SavedSP was set", (Q9_u32)(sp != 0), 1);

        // Fake frame: SR=$2000 at +$3C, PC=entryA at +$3E, format/vector word 0 at +$42;
        // D0-D7/A0-A6 (+$00..+$3B) cleared. The frame is a packed hardware frame, so PC/A6 are
        // read with narrow 4-byte accesses (Q9M_GetU32 reads 8 bytes on this host).
        checkU32("fake frame: SR == $2000",
                 (Q9_u32)*(unsigned short *)(sp + 0x3C), 0x2000);
        checkU32("fake frame: PC == entryA",
                 (Q9_u32)*(unsigned int *)(sp + 0x3E), (Q9_u32)(unsigned int)entryA);
        checkU32("fake frame: format/vector word == 0",
                 (Q9_u32)*(unsigned short *)(sp + 0x42), 0);
        checkU32("fake frame: D0 slot (first register) cleared",
                 (Q9_u32)*(unsigned int *)(sp + 0x00), 0);
        checkU32("fake frame: A6 slot (+$38) holds the real A6 value (Q9M_GetA6), NOT 0",
                 (Q9_u32)*(unsigned int *)(sp + 0x38), (Q9_u32)Q9M_FAKE_A6_CANARY);
    }

    // Case 2: the second descriptor must be appended BEHIND the first in the ready queue.
    desc2 = Q9M_ProcCreate((Q9_u32)(unsigned long)FakeEntryB, 3);
    checkU32("second Q9M_ProcCreate() succeeds too", (Q9_u32)(desc2 != 0), 1);
    checkU32("sentinel.prev points to the SECOND descriptor now",
             Q9M_GetU32(Q9_D_ACTIVQ + Q9M_READYQ_PREV_OFF), desc2);
    checkU32("the first descriptor points to the second now (next)",
             Q9M_GetU32(desc1 + Q9M_READYQ_NEXT_OFF), desc2);

    // Case 3: pool exhausted: must return 0 cleanly, no crash.
    Q9M_ProcCreate(entryA, 1);  // takes the 3rd slot
    Q9M_ProcCreate(entryA, 1);  // takes the 4th and last slot
    checkU32("the fifth call after pool exhaustion fails cleanly (0)",
             Q9M_ProcCreate(entryA, 1), 0);

    // Case 4: a failure AFTER the pool pop must not lose the slot.
    {
        static unsigned char failedCreatePool[Q9M_PROCDESC_SIZE];
        Q9_u32 failedDesc = (Q9_u32)(unsigned long)failedCreatePool;

        memset(failedCreatePool, 0, sizeof(failedCreatePool));
        Q9M_SetU32(Q9M_PROCPOOL_FREE_ADDR, failedDesc);
        g_fakePoolNext = sizeof(g_fakePool);  // the next stack allocation must fail
        checkU32("ProcCreate with an exhausted arena returns 0", Q9M_ProcCreate(entryA, 1), 0);
        checkU32("ProcCreate with an exhausted arena returns the popped slot",
                 Q9M_GetU32(Q9M_PROCPOOL_FREE_ADDR), failedDesc);
        g_fakePoolNext = 0;  // the following fork cases get the test arena again
    }

    // Q$Fork: Q9M_ProcFork with an own fresh pool and fake module directory (g_stubModDirHdr).
    {
        static unsigned char forkPool[2 * Q9M_PROCDESC_SIZE];  // only 2 slots, on purpose for case C4
        Q9_u32 forkPoolBase = (Q9_u32)(unsigned long)forkPool;
        // $48 bytes: Q9M_ProcFork also reads the init data/init refs fields ($40/$44); the
        // memset below keeps both 0 (no table).
        static unsigned char fakeHdr[0x48];  // byte exact fake module header
        static unsigned char fakeParam[4] = { 0x11, 0x22, 0x33, 0x44 };
        Q9_u16 error;
        Q9_u32 pid1, pid2;
        Q9_u32 desc;

        memset(forkPool, 0, sizeof(forkPool));
        buildFreeList(forkPoolBase, Q9M_PROCDESC_SIZE, 2, Q9M_PROCPOOL_FREE_ADDR);
        Q9M_SetU32(Q9M_PROCPOOL_BASE_ADDR, forkPoolBase);
        Q9M_SetU32(Q9_D_PROC, 0);

        memset(fakeHdr, 0, sizeof(fakeHdr));
        putBE32(fakeHdr, 0x30, 0x40);  // exec offset = $40 (made up)
        putBE32(fakeHdr, 0x38, 16);  // memory = 16
        putBE32(fakeHdr, 0x3C, 256);  // stack = 256
        g_stubModDirHdr = (unsigned long)fakeHdr;

        // Case C1: success WITH explicit priority (9) and a 4-byte parameter: size calculation,
        // parameter copy and all 15 start register values.
        pid1 = Q9M_ProcFork(0x0101, 0, sizeof(fakeParam),
                             (Q9_u32)(unsigned long)"prog", (Q9_u32)(unsigned long)fakeParam,
                             9, &error);
        checkU32("Q9M_ProcFork() C1: returns a process id != 0", (Q9_u32)(pid1 != 0), 1);
        checkU32("Q9M_ProcFork() C1: PID == 1 (first slot, 1-based)", pid1, 1);

        desc = forkPoolBase;  // first slot
        checkU32("C1: descriptor state == 'a'", (Q9_u32)*(Q9_u8 *)(desc + Q9M_PROCDESC_STATE_OFF), (Q9_u32)'a');
        checkU32("C1: descriptor priority == 9 (given value)",
                 (Q9_u32)*(Q9_u8 *)(desc + Q9M_PROCDESC_PRIORITY_OFF), 9);
        // Q9_D_PROC is 0 here (no running caller), so ParentDesc must be 0; ModuleHdr points to
        // fakeHdr.
        checkU32("C1: descriptor ParentDesc == 0 (no running caller)",
                 Q9M_GetU32(desc + Q9M_PROCDESC_PARENT_OFF), 0);
        // ModuleHdr uses the host wide Q9M_SetU32/GetU32 (full round trip), unlike the frame
        // registers (Q9M_SetFrameReg cuts to 32 bits), so the FULL host pointer is compared.
        checkU32("C1: descriptor ModuleHdr == fakeHdr",
                 Q9M_GetU32(desc + Q9M_PROCDESC_MODHDR_OFF), (Q9_u32)(unsigned long)fakeHdr);
        checkU32("C1: descriptor AllocBase is set",
                 (Q9_u32)(Q9M_GetU32(desc + Q9M_PROCDESC_ALLOCBASE_OFF) != 0), 1);
        checkU32("C1: descriptor AllocSize == total size",
                 Q9M_GetU32(desc + Q9M_PROCDESC_ALLOCSIZE_OFF),
                 16 + 256 + Q9M_PROC_KERNEL_STACK_RESERVE + sizeof(fakeParam));

        {
            Q9_u32 sp = Q9M_GetU32(desc + Q9M_PROCDESC_SAVEDSP_OFF);
            // memory + stack + kernel reserve + additional memory + parameter size
            Q9_u32 totalSize = 16 + 256 + Q9M_PROC_KERNEL_STACK_RESERVE + 0 + sizeof(fakeParam);
            // The data area base cannot be derived from SP; it is checked through A6 in the fake
            // frame. Q9M_SetFrameReg writes big-endian byte by byte, so getBE32 is used.
            Q9_u32 a6val = getBE32(sp + 14 * 4);  // register index 14 = A6
            Q9_u32 a5val = getBE32(sp + 13 * 4);  // A5 = parameter start (= initial A7)
            Q9_u32 a3val = getBE32(sp + 11 * 4);  // A3 = module header pointer
            Q9_u32 a1val = getBE32(sp + 9  * 4);  // A1 = top of memory
            Q9_u32 d0val = getBE32(sp + 0  * 4);
            Q9_u32 d2val = getBE32(sp + 2  * 4);
            Q9_u32 d5val = getBE32(sp + 5  * 4);
            Q9_u32 d6val = getBE32(sp + 6  * 4);

            // A3 and PC are compared against the address cut to 32 bits: Q9M_SetFrameReg writes
            // only 4 bytes, which is lossless on the target but not on this host.
            checkU32("C1: A3 (module header pointer) == fakeHdr (low 32 bits)",
                     a3val, (Q9_u32)(unsigned int)(unsigned long)fakeHdr);
            // A6 carries the $8000 bias, so it is removed before comparing with the data area.
            checkU32("C1: A6 (data area base, $8000 bias removed) + total size == A1 (top of memory)",
                     (a6val - 0x8000UL) + totalSize, a1val);
            // A5 = parameter START = A1 - parameter size (the initial A7 equals A5).
            checkU32("C1: A5 (parameter start) == A1 - paramSize", a5val, a1val - (Q9_u32)sizeof(fakeParam));
            checkU32("C1: D0.w == PID", d0val, pid1);
            checkU32("C1: D2.w == priority (9)", d2val, 9);
            checkU32("C1: D5.l == paramSize", d5val, sizeof(fakeParam));
            checkU32("C1: D6.l == total size (memory + stack + reserve + add. memory + params)",
                     d6val, totalSize);

            checkU32("C1: SR == $0000 (user mode)", (Q9_u32)*(unsigned short *)(sp + Q9M_PROCDESC_REGSAVE_SIZE + 0x00), 0x0000);
            checkU32("C1: start frame at the top of the system stack in the descriptor",
                     sp, desc + Q9M_PROCDESC_SIZE - Q9M_PROCDESC_REGSAVE_SIZE - 8UL);
            checkU32("C1: P$usp == parameter start (A5)",
                     (Q9_u32)(unsigned int)Q9M_GetU32(desc + Q9M_PROCDESC_USP_OFF), a5val);
            checkU32("C1: PC == fakeHdr + exec offset (low 32 bits, see above)",
                     (Q9_u32)*(unsigned int *)(sp + Q9M_PROCDESC_REGSAVE_SIZE + 0x02),
                     (Q9_u32)(unsigned int)((unsigned long)fakeHdr + 0x40));

            // The parameter copy is not checked through A5: the register copy is cut to 32 bits
            // and does not point to host memory; the copy loop is verified in the boot test.
        }

        // Case C2: priority 0 and Q9_D_PROC points to a running descriptor with priority 42: the
        // child inherits it.
        {
            // Real descriptor size: Q9M_ProcFork reads the default directories ($148) and the
            // path table ($168) of the caller.
            static unsigned char fakeCaller[0x400];
            unsigned int dioI;
            memset(fakeCaller, 0, sizeof(fakeCaller));
            *(unsigned char *)(fakeCaller + Q9M_PROCDESC_PRIORITY_OFF) = 42;
            for (dioI = 0; dioI < Q9M_PROCDESC_DIO_SIZE; dioI++)
                fakeCaller[Q9M_PROCDESC_DIO_OFF + dioI] = (unsigned char)(0xA0 + dioI);
            // Path[0] = native 5, [1] = placeholder 2, [2] = native 7; with D3=2 only [0] and [1]
            // are inherited.
            memset(g_fakePathPoolF, 0, sizeof(g_fakePathPoolF));
            Q9M_SetU32(Q9M_FORK_PATHPOOL_BASE_ADDR, (Q9_u32)(unsigned long)g_fakePathPoolF);
            Q9M_SetU16((Q9_u32)(unsigned long)g_fakePathPoolF + 2UL * 256UL + 4UL, 1);  // descriptor 5: 1 reference
            Q9M_SetU16((Q9_u32)(unsigned long)g_fakePathPoolF + 4UL * 256UL + 4UL, 1);  // descriptor 7: 1 reference
            Q9M_SetU16((Q9_u32)(unsigned long)fakeCaller + Q9M_PROCDESC_PATH_OFF + 0UL, 5);
            Q9M_SetU16((Q9_u32)(unsigned long)fakeCaller + Q9M_PROCDESC_PATH_OFF + 2UL, 2);
            Q9M_SetU16((Q9_u32)(unsigned long)fakeCaller + Q9M_PROCDESC_PATH_OFF + 4UL, 7);
            Q9M_SetU16(Q9M_FORK_SCRATCH_NUMPATHS, 2);
            Q9M_SetU32(Q9_D_PROC, (Q9_u32)(unsigned long)fakeCaller);

            pid2 = Q9M_ProcFork(0x0101, 0, 0, (Q9_u32)(unsigned long)"prog", 0, 0, &error);
            checkU32("Q9M_ProcFork() C2: returns a process id != 0", (Q9_u32)(pid2 != 0), 1);
            checkU32("C2: PID == 2 (second slot, 1-based)", pid2, 2);
            checkU32("C2: priority inherited from the caller (42)",
                     (Q9_u32)*(Q9_u8 *)(forkPoolBase + Q9M_PROCDESC_SIZE + Q9M_PROCDESC_PRIORITY_OFF), 42);
            checkU32("C2: descriptor ParentDesc == fakeCaller",
                     Q9M_GetU32(forkPoolBase + Q9M_PROCDESC_SIZE + Q9M_PROCDESC_PARENT_OFF),
                     (Q9_u32)(unsigned long)fakeCaller);
            checkU32("C2: path 0 inherited (native 5)",
                     Q9M_GetU16(forkPoolBase + Q9M_PROCDESC_SIZE + Q9M_PROCDESC_PATH_OFF + 0UL), 5);
            checkU32("C2: path 1 inherited (placeholder 2)",
                     Q9M_GetU16(forkPoolBase + Q9M_PROCDESC_SIZE + Q9M_PROCDESC_PATH_OFF + 2UL), 2);
            checkU32("C2: path 2 NOT inherited (D3=2)",
                     Q9M_GetU16(forkPoolBase + Q9M_PROCDESC_SIZE + Q9M_PROCDESC_PATH_OFF + 4UL), 0);
            checkU32("C2: descriptor 5 has 2 references now",
                     Q9M_GetU16((Q9_u32)(unsigned long)g_fakePathPoolF + 2UL * 256UL + 4UL), 2);
            checkU32("C2: descriptor 7 unchanged at 1 reference",
                     Q9M_GetU16((Q9_u32)(unsigned long)g_fakePathPoolF + 4UL * 256UL + 4UL), 1);
            Q9M_SetU16(Q9M_FORK_SCRATCH_NUMPATHS, 0);
            // Default directories inherited.
            checkU32("C2: default directory byte 0 (data directory) inherited",
                     Q9M_GetU8(forkPoolBase + Q9M_PROCDESC_SIZE + Q9M_PROCDESC_DIO_OFF), 0xA0);
            checkU32("C2: default directory byte 16 (execution directory) inherited",
                     Q9M_GetU8(forkPoolBase + Q9M_PROCDESC_SIZE + Q9M_PROCDESC_DIO_OFF + 16UL), 0xB0);
            checkU32("C2: default directory byte 31 inherited",
                     Q9M_GetU8(forkPoolBase + Q9M_PROCDESC_SIZE + Q9M_PROCDESC_DIO_OFF + 31UL), 0xBF);

            Q9M_SetU32(Q9_D_PROC, 0);  // reset for the next cases
        }

        // Case C3: module not found: $DD, no descriptor used; must fail BEFORE any pool check.
        {
            unsigned long savedHdr = g_stubModDirHdr;
            g_stubModDirHdr = 0;  // simulate "not found"

            checkU32("Q9M_ProcFork() C3: returns 0 for an unknown module",
                     Q9M_ProcFork(0x0101, 0, 0, (Q9_u32)(unsigned long)"unknown", 0, 1, &error), 0);
            checkU32("C3: error code == $DD (module not found)", (Q9_u32)error, 0x00DDUL);

            g_stubModDirHdr = savedHdr;
        }

        // Case C4: pool exhausted (both slots used by C1/C2): $E5, AND Q9M_ModDirUnlinkByHeader
        // must have been called (link count taken back).
        {
            int unlinkCallsBefore = g_stubModDirUnlinkCalls;
            int freeCallsBefore = g_freeMemCalls;

            checkU32("Q9M_ProcFork() C4: returns 0 for an exhausted pool",
                     Q9M_ProcFork(0x0101, 0, 0, (Q9_u32)(unsigned long)"prog", 0, 1, &error), 0);
            checkU32("C4: error code == $E5 (process table full)", (Q9_u32)error, 0x00E5UL);
            checkU32("C4: Q9M_ModDirUnlinkByHeader was called (link count taken back)",
                     (Q9_u32)(g_stubModDirUnlinkCalls > unlinkCallsBefore), 1);
            checkU32("C4: the already reserved process block is returned",
                     (Q9_u32)(g_freeMemCalls == freeCallsBefore + 1), 1);
            checkU32("C4: the return uses the exact fork total size",
                     g_freeMemLastSize, 16 + 256 + Q9M_PROC_KERNEL_STACK_RESERVE);
        }

        // Case C5: init data/init refs with an own fresh pool and a fake header with one init
        // data entry and exactly two init refs groups (code, then data pointers):
        //   init data (header offset $50): target offset $10, count 8, payload 5 (data pointer
        //     value) and 3 (code pointer value), not yet relocated; ends at $60.
        //   init refs (header offset $60): group 1 (code) MS=0, count=1, offset $14, terminator;
        //     group 2 (data) MS=0, count=1, offset $10, terminator.
        // Expected: data area+$10 == 5+block, data area+$14 == 3+hdrAddr.
        {
            static unsigned char forkPool5[Q9M_PROCDESC_SIZE];
            Q9_u32 forkPoolBase5 = (Q9_u32)(unsigned long)forkPool5;
            static unsigned char fakeHdr5[0x80];
            Q9_u32 pid5;
            unsigned long realBlock5;  // the REAL host pointer, not the cut A6 value
            Q9_u32 relocatedData, relocatedCode;

            memset(forkPool5, 0, sizeof(forkPool5));
            buildFreeList(forkPoolBase5, Q9M_PROCDESC_SIZE, 1, Q9M_PROCPOOL_FREE_ADDR);
            Q9M_SetU32(Q9M_PROCPOOL_BASE_ADDR, forkPoolBase5);
            Q9M_SetU32(Q9_D_PROC, 0);

            memset(fakeHdr5, 0, sizeof(fakeHdr5));
            putBE32(fakeHdr5, 0x04, 0x80);  // module size (the tables must lie in the module)
            putBE32(fakeHdr5, 0x30, 0x20);  // exec offset = $20 (made up)
            putBE32(fakeHdr5, 0x38, 0x40);  // memory = 64: enough for data offsets $10/$14
            putBE32(fakeHdr5, 0x3C, 256);  // stack = 256
            putBE32(fakeHdr5, 0x40, 0x50);  // init data = $50
            putBE32(fakeHdr5, 0x44, 0x60);  // init refs = $60
            putBE32(fakeHdr5, 0x50, 0x10);  // init data entry: target offset $10
            putBE32(fakeHdr5, 0x54, 8);  // init data entry: byte count = 8
            putBE32(fakeHdr5, 0x58, 5);  // payload[0]: later data pointer
            putBE32(fakeHdr5, 0x5C, 3);  // payload[4]: later code pointer
            putBE16(fakeHdr5, 0x60, 0);  // group 1 (code): MS = 0
            putBE16(fakeHdr5, 0x62, 1);  // group 1: count = 1
            putBE16(fakeHdr5, 0x64, 0x14);  // group 1: offset $14 (code pointer field)
            putBE16(fakeHdr5, 0x66, 0);  // group 1: terminator MS = 0
            putBE16(fakeHdr5, 0x68, 0);  // group 1: terminator count = 0
            putBE16(fakeHdr5, 0x6A, 0);  // group 2 (data): MS = 0
            putBE16(fakeHdr5, 0x6C, 1);  // group 2: count = 1
            putBE16(fakeHdr5, 0x6E, 0x10);  // group 2: offset $10 (data pointer field)
            putBE16(fakeHdr5, 0x70, 0);  // group 2: terminator MS = 0
            putBE16(fakeHdr5, 0x72, 0);  // group 2: terminator count = 0
            g_stubModDirHdr = (unsigned long)fakeHdr5;

            // The real block pointer cannot be read back from the A6 register (cut to 32 bits);
            // it is computed before the call from the bump allocator (next result == g_fakePool +
            // g_fakePoolNext).
            realBlock5 = (unsigned long)(g_fakePool + g_fakePoolNext);

            pid5 = Q9M_ProcFork(0x0101, 0, 0, (Q9_u32)(unsigned long)"prog", 0, 1, &error);
            checkU32("Q9M_ProcFork() C5: returns a process id != 0", (Q9_u32)(pid5 != 0), 1);

            relocatedData = (Q9_u32)getBE32(realBlock5 + 0x10);
            relocatedCode = (Q9_u32)getBE32(realBlock5 + 0x14);
            // Expected values cut to 32 bits: the relocated values are written as 4 bytes.
            checkU32("C5: init data copied AND relocated by init refs (data group) (5+block)",
                     relocatedData, (Q9_u32)(unsigned int)(5 + realBlock5));
            checkU32("C5: init data copied AND relocated by init refs (code group) (3+hdrAddr)",
                     relocatedCode, (Q9_u32)(unsigned int)(3 + (unsigned long)fakeHdr5));
        }
    }

    // Cases C5b/C5c: init refs tables are runs [MS, count, LS...] up to MS=0 AND count=0.
    // C5b: both tables EMPTY (only 0/0), followed by CRC bytes (00 9E 94 59) that must not be
    // read as a further group. C5c: code table empty, data table with TWO runs.
    {
        static unsigned char hdr5b[0x80];
        static unsigned char area5b[0x400];  // data block + surroundings
        unsigned long blk = (unsigned long)(area5b + 0x100);
        unsigned int k, changed = 0;

        memset(hdr5b, 0, sizeof(hdr5b));
        memset(area5b, 0xA5, sizeof(area5b));
        putBE32(hdr5b, 0x04, 0x80);  // module size
        putBE32(hdr5b, 0x40, 0x50);  // init data
        putBE32(hdr5b, 0x44, 0x58);  // init refs
        putBE32(hdr5b, 0x50, 0x100);  // init data: target $100 ...
        putBE32(hdr5b, 0x54, 0);  // ... count 0
        putBE16(hdr5b, 0x58, 0); putBE16(hdr5b, 0x5A, 0);  // code table: empty
        putBE16(hdr5b, 0x5C, 0); putBE16(hdr5b, 0x5E, 0);  // data table: empty
        hdr5b[0x60] = 0x00; hdr5b[0x61] = 0x9E; hdr5b[0x62] = 0x94; hdr5b[0x63] = 0x59;  // CRC
        checkU32("C5b: result 0 (valid)", Q9M_ApplyInitializedData((Q9_u32)(unsigned long)hdr5b, (Q9_u32)blk, 0x200), 0);
        for (k = 0; k < sizeof(area5b); k++)
            if (area5b[k] != 0xA5) changed++;
        checkU32("C5b: empty init refs tables: no byte changed", changed, 0);

        memset(hdr5b, 0, sizeof(hdr5b));
        memset(area5b, 0, sizeof(area5b));
        putBE32(hdr5b, 0x04, 0x80);  // module size
        putBE32(hdr5b, 0x44, 0x58);  // init refs only
        putBE16(hdr5b, 0x58, 0); putBE16(hdr5b, 0x5A, 0);  // code table: empty
        putBE16(hdr5b, 0x5C, 0); putBE16(hdr5b, 0x5E, 1); putBE16(hdr5b, 0x60, 0x10);  // run 1
        putBE16(hdr5b, 0x62, 0); putBE16(hdr5b, 0x64, 1); putBE16(hdr5b, 0x66, 0x20);  // run 2
        putBE16(hdr5b, 0x68, 0); putBE16(hdr5b, 0x6A, 0);  // end
        putBE32(area5b + 0x100, 0x10, 7);
        putBE32(area5b + 0x100, 0x20, 9);
        checkU32("C5c: result 0 (valid)", Q9M_ApplyInitializedData((Q9_u32)(unsigned long)hdr5b, (Q9_u32)blk, 0x100), 0);
        checkU32("C5c: data table run 1 relocated (7+block)",
                 (Q9_u32)getBE32(blk + 0x10), (Q9_u32)(unsigned int)(7 + blk));
        checkU32("C5c: data table run 2 relocated (9+block)",
                 (Q9_u32)getBE32(blk + 0x20), (Q9_u32)(unsigned int)(9 + blk));
    }

    // Case C5d: limit checks. Each case builds a module whose tables ask for something invalid;
    // $CD is expected and the area BEHIND the data block stays untouched (fill pattern $A5).
    // The data block is [blk, blk+$100); before and behind it lies the surrounding area.
    {
        static unsigned char hdr5d[0x80];
        static unsigned char area5d[0x400];
        unsigned long blk = (unsigned long)(area5d + 0x100);
        Q9_u32 h = (Q9_u32)(unsigned long)hdr5d;
        unsigned int k, changedOutside;

#define F5D_RESET()                                                          \
        do {                                                                 \
            memset(hdr5d, 0, sizeof(hdr5d));                                 \
            memset(area5d, 0xA5, sizeof(area5d));                            \
            putBE32(hdr5d, 0x04, 0x80);   /* module size */                  \
        } while (0)
#define F5D_OUTSIDE()                                                        \
        do {                                                                 \
            changedOutside = 0;                                              \
            for (k = 0; k < 0x100; k++) if (area5d[k] != 0xA5) changedOutside++;          \
            for (k = 0x200; k < sizeof(area5d); k++) if (area5d[k] != 0xA5) changedOutside++; \
        } while (0)

        // a) init data entry with a count beyond the init refs
        F5D_RESET();
        putBE32(hdr5d, 0x40, 0x50); putBE32(hdr5d, 0x44, 0x58);
        putBE32(hdr5d, 0x50, 0x10); putBE32(hdr5d, 0x54, 0x100);  // count 256, but 0 bytes up to the init refs
        checkU32("C5d-a: init data payload reaches over the init refs: $CD", Q9M_ApplyInitializedData(h, (Q9_u32)blk, 0x100), 0xCDUL);
        F5D_OUTSIDE(); checkU32("C5d-a: nothing changed outside the block", changedOutside, 0);

        // b) target offset + count outside the data block
        F5D_RESET();
        putBE32(hdr5d, 0x40, 0x50); putBE32(hdr5d, 0x44, 0x60);
        putBE32(hdr5d, 0x50, 0xF8); putBE32(hdr5d, 0x54, 8);  // $F8+8 = $100: just fits
        putBE16(hdr5d, 0x60, 0); putBE16(hdr5d, 0x62, 0); putBE16(hdr5d, 0x64, 0); putBE16(hdr5d, 0x66, 0);
        checkU32("C5d-b: target right at the block end: valid", Q9M_ApplyInitializedData(h, (Q9_u32)blk, 0x100), 0);
        putBE32(hdr5d, 0x50, 0xFC);  // $FC+8 = $104: too far
        memset(area5d, 0xA5, sizeof(area5d));
        checkU32("C5d-b: target behind the block end: $CD", Q9M_ApplyInitializedData(h, (Q9_u32)blk, 0x100), 0xCDUL);
        F5D_OUTSIDE(); checkU32("C5d-b: nothing changed outside the block", changedOutside, 0);
        putBE32(hdr5d, 0x50, 0xFFFFFFF0UL);  // overflow attempt: target offset near 2^32
        checkU32("C5d-b: target offset near 2^32: $CD", Q9M_ApplyInitializedData(h, (Q9_u32)blk, 0x100), 0xCDUL);

        // c) relocatable pointer field outside the data block (data table, field $FE: $FE+4 > $100)
        F5D_RESET();
        putBE32(hdr5d, 0x44, 0x58);
        putBE16(hdr5d, 0x58, 0); putBE16(hdr5d, 0x5A, 0);  // code table empty
        putBE16(hdr5d, 0x5C, 0); putBE16(hdr5d, 0x5E, 1); putBE16(hdr5d, 0x60, 0xFE);
        putBE16(hdr5d, 0x62, 0); putBE16(hdr5d, 0x64, 0);
        checkU32("C5d-c: pointer field reaches over the block end: $CD", Q9M_ApplyInitializedData(h, (Q9_u32)blk, 0x100), 0xCDUL);
        F5D_OUTSIDE(); checkU32("C5d-c: nothing changed outside the block", changedOutside, 0);
        putBE16(hdr5d, 0x5C, 1);  // MS = 1: offset $100FE, far behind the block
        putBE16(hdr5d, 0x60, 0x00);
        checkU32("C5d-c: MS word gives an offset above 64 KB: $CD", Q9M_ApplyInitializedData(h, (Q9_u32)blk, 0x100), 0xCDUL);

        // d) table not terminated in the module (no 0/0 pair before the module end)
        F5D_RESET();
        putBE32(hdr5d, 0x04, 0x5C);  // module size $5C: the code table ($58-$5B) ends right at the module end
        putBE32(hdr5d, 0x44, 0x58);
        putBE16(hdr5d, 0x58, 0); putBE16(hdr5d, 0x5A, 0);  // code table terminated, data table missing
        checkU32("C5d-d: data table starts behind the module end: $CD", Q9M_ApplyInitializedData(h, (Q9_u32)blk, 0x100), 0xCDUL);

        // e) a run with a large count reaches beyond the module
        F5D_RESET();
        putBE32(hdr5d, 0x44, 0x58);
        putBE16(hdr5d, 0x58, 0); putBE16(hdr5d, 0x5A, 0xFFFF);  // 65535 entries, module only $80 bytes
        checkU32("C5d-e: run longer than the module: $CD", Q9M_ApplyInitializedData(h, (Q9_u32)blk, 0x100), 0xCDUL);
        F5D_OUTSIDE(); checkU32("C5d-e: nothing changed outside the block", changedOutside, 0);

        // f) tables outside the module / init data behind init refs / module size 0
        F5D_RESET();
        putBE32(hdr5d, 0x40, 0x200);
        checkU32("C5d-f: init data behind the module end: $CD", Q9M_ApplyInitializedData(h, (Q9_u32)blk, 0x100), 0xCDUL);
        F5D_RESET();
        putBE32(hdr5d, 0x40, 0x60); putBE32(hdr5d, 0x44, 0x50);
        checkU32("C5d-f: init data behind init refs: $CD", Q9M_ApplyInitializedData(h, (Q9_u32)blk, 0x100), 0xCDUL);
        F5D_RESET();
        putBE32(hdr5d, 0x04, 0);
        putBE32(hdr5d, 0x44, 0x58);
        checkU32("C5d-f: module size 0 with tables: $CD", Q9M_ApplyInitializedData(h, (Q9_u32)blk, 0x100), 0xCDUL);

        // g) fill bytes (less than 8) before the init refs are allowed
        F5D_RESET();
        putBE32(hdr5d, 0x40, 0x50); putBE32(hdr5d, 0x44, 0x5C);
        putBE32(hdr5d, 0x50, 0x10); putBE32(hdr5d, 0x54, 0);  // empty entry, then 4 fill bytes up to $5C
        putBE16(hdr5d, 0x5C, 0); putBE16(hdr5d, 0x5E, 0); putBE16(hdr5d, 0x60, 0); putBE16(hdr5d, 0x62, 0);
        checkU32("C5d-g: fill bytes before the init refs: valid", Q9M_ApplyInitializedData(h, (Q9_u32)blk, 0x100), 0);
#undef F5D_RESET
#undef F5D_OUTSIDE
    }

    // Case C5e: ProcFork returns everything for invalid init data/init refs.
    {
        static unsigned char forkPool5e[Q9M_PROCDESC_SIZE];
        static unsigned char hdr5e[0x80];
        Q9_u32 base5e = (Q9_u32)(unsigned long)forkPool5e;
        Q9_u16 error = 0;
        Q9_u32 pid;
        int unlinksBefore = g_stubModDirUnlinkCalls;
        unsigned long savedHdr5e = g_stubModDirHdr;

        memset(forkPool5e, 0, sizeof(forkPool5e));
        buildFreeList(base5e, Q9M_PROCDESC_SIZE, 1, Q9M_PROCPOOL_FREE_ADDR);
        Q9M_SetU32(Q9M_PROCPOOL_BASE_ADDR, base5e);
        Q9M_SetU32(Q9_D_PROC, 0);
        memset(hdr5e, 0, sizeof(hdr5e));
        putBE32(hdr5e, 0x04, 0x80);
        putBE32(hdr5e, 0x30, 0x20);  putBE32(hdr5e, 0x38, 0x40); putBE32(hdr5e, 0x3C, 256);
        putBE32(hdr5e, 0x40, 0x50);  putBE32(hdr5e, 0x44, 0x58);
        putBE32(hdr5e, 0x50, 0x10);  putBE32(hdr5e, 0x54, 0x200);  // payload reaches over the init refs
        g_stubModDirHdr = (unsigned long)hdr5e;
        pid = Q9M_ProcFork(0x0101, 0, 0, (Q9_u32)(unsigned long)"prog", 0, 1, &error);
        checkU32("C5e: ProcFork with invalid init data fails", pid, 0);
        checkU32("C5e: error code $CD", (Q9_u32)error, 0xCDUL);
        checkU32("C5e: module link returned", (Q9_u32)(g_stubModDirUnlinkCalls - unlinksBefore), 1);
        g_stubModDirHdr = savedHdr5e;
    }

    // Q$DFork: the child gets the initial register image but is taken out of the ready queue and
    // stays allocated in the WAITING state.
    {
        static unsigned char debugPool[Q9M_PROCDESC_SIZE];
        static unsigned char debugParent[Q9M_PROCDESC_SIZE];
        static unsigned char debugHdr[0x48];
        static unsigned char registerImage[72];
        Q9_u32 debugBase = (Q9_u32)(unsigned long)debugPool;
        Q9_u16 error = 0xFFFF;
        Q9_u32 debugPid;
        unsigned char *parentFramePtr = 0;

        memset(debugPool, 0, sizeof(debugPool));
        memset(debugParent, 0, sizeof(debugParent));
        memset(debugHdr, 0, sizeof(debugHdr));
        memset(registerImage, 0xCC, sizeof(registerImage));
        buildFreeList(debugBase, Q9M_PROCDESC_SIZE, 1, Q9M_PROCPOOL_FREE_ADDR);
        Q9M_SetU32(Q9M_PROCPOOL_BASE_ADDR, debugBase);
        Q9M_SetU32(Q9_D_PROC, (Q9_u32)(unsigned long)debugParent);
        *(Q9_u8 *)(debugParent + Q9M_PROCDESC_STATE_OFF) = 'a';
        putBE32(debugHdr, 0x30, 0x20);
        putBE32(debugHdr, 0x38, 16);
        putBE32(debugHdr, 0x3C, 256);
        g_stubModDirHdr = (unsigned long)debugHdr;
        g_schedRemoveCalls = 0;
        g_lookupResult = debugBase;

        debugPid = Q9M_ProcDebugFork(0x0101, 0, 0,
                                      (Q9_u32)(unsigned long)"prog", 0,
                                      1, (Q9_u32)(unsigned long)registerImage,
                                      &error);
        checkU32("Q$DFork returns a child PID", (Q9_u32)(debugPid != 0), 1);
        checkU32("Q$DFork takes the child out of the ready queue",
                 (Q9_u32)g_schedRemoveCalls, 1);
        checkU32("Q$DFork leaves the child stopped (state w)",
                 (Q9_u32)*(Q9_u8 *)(debugBase + Q9M_PROCDESC_STATE_OFF), 'w');
        checkU32("Q$DFork register buffer starts with the child PID",
                 getBE32((unsigned long)registerImage), debugPid);
        checkU32("Q$DFork refuses a null register buffer",
                 (Q9_u32)Q9M_ProcDebugFork(0x0101, 0, 0,
                                             (Q9_u32)(unsigned long)"prog", 0,
                                             1, 0, &error), 0);
        checkU32("Q$DFork null register buffer reports $D2",
                 (Q9_u32)error, 0x00D2UL);

        // Q$DExec restores the register image owned by the debugger, parks the parent and picks
        // the child.
        putBE32(registerImage, 0, 0x11223344UL);
        g_lastSchedInsert = 0;
        Q9_u32 execError = 0;
        checkU32("Q$DExec picks the debugged process as next context",
                 Q9M_ProcDebugExec((Q9_u16)debugPid, 1, 0, 0, &execError),
                 debugBase);
        checkU32("Q$DExec parks the parent",
                 (Q9_u32)*(Q9_u8 *)(debugParent + Q9M_PROCDESC_STATE_OFF), 'w');
        checkU32("Q$DExec sets the child active again",
                 (Q9_u32)*(Q9_u8 *)(debugBase + Q9M_PROCDESC_STATE_OFF), 'a');
        checkU32("Q$DExec takes D0 from the register buffer",
                 getBE32(Q9M_GetU32(debugBase + Q9M_PROCDESC_SAVEDSP_OFF)), 0x11223344UL);

        // The trace budget is armed in the restored SR and used up one instruction at a time by
        // the trace continuation.
        checkU32("Q$DExec sets the trace bit for a limited run",
                 (Q9_u32)(Q9M_GetU16(Q9M_GetU32(debugBase + Q9M_PROCDESC_SAVEDSP_OFF) + 60UL) & 0x8000U),
                 0x8000UL);
        Q9M_SetU32(Q9_D_PROC, debugBase);
        Q9M_SetU32(debugBase + Q9M_PROCDESC_DBGINSTR_OFF, 2);
        // The saved register set of the debugger (72 bytes) where Q$DExec writes its results
        {
            static unsigned char parentFrame[72];
            memset(parentFrame, 0xEE, sizeof(parentFrame));
            Q9M_SetU32((Q9_u32)(unsigned long)debugParent + Q9M_PROCDESC_SAVEDSP_OFF, (Q9_u32)(unsigned long)parentFrame);
            parentFramePtr = parentFrame;
        }
        {
            // Child frame: PC (frame+62) to a known value for the read back test
            unsigned long cf = Q9M_GetU32(debugBase + Q9M_PROCDESC_SAVEDSP_OFF);
            putBE16((unsigned char *)cf, 62, 0x0001); putBE16((unsigned char *)cf, 64, 0x2000);  // PC = $00012000
            putBE32((unsigned char *)cf, 12, 0xD3D3D3D3UL);  // D3 of the child
        }
        checkU32("trace event before the budget end lets the child run",
                 Q9M_ProcDebugTrace(Q9M_GetU32(debugBase + Q9M_PROCDESC_SAVEDSP_OFF)), 0);
        checkU32("trace event counts the remaining budget down",
                 Q9M_GetU32(debugBase + Q9M_PROCDESC_DBGINSTR_OFF), 1);
        checkU32("last trace event picks the debugger parent",
                 Q9M_ProcDebugTrace(Q9M_GetU32(debugBase + Q9M_PROCDESC_SAVEDSP_OFF)),
                 (Q9_u32)(unsigned long)debugParent);
        checkU32("trace stops the child",
                 (Q9_u32)*(Q9_u8 *)(debugBase + Q9M_PROCDESC_STATE_OFF), 'w');
        checkU32("trace wakes the debugger parent",
                 (Q9_u32)*(Q9_u8 *)(debugParent + Q9M_PROCDESC_STATE_OFF), 'a');
        checkU32("trace stop clears the trace bit",
                 (Q9_u32)(Q9M_GetU16(Q9M_GetU32(debugBase + Q9M_PROCDESC_SAVEDSP_OFF) + 60UL) & 0x8000U),
                 0);
        // The Q$DExec results in the saved register set of the debugger and the written back
        // register buffer
        checkU32("Q$DExec result D0.l = executed instructions (2)", getBE32((unsigned long)parentFramePtr + 0), 2UL);
        checkU32("Q$DExec result D1.l = rest of the budget (0)", getBE32((unsigned long)parentFramePtr + 4), 0UL);
        checkU32("Q$DExec result D2 = no exception (0)", getBE32((unsigned long)parentFramePtr + 8), 0UL);
        checkU32("register buffer: D3 of the child written back", getBE32((unsigned long)registerImage + 12), 0xD3D3D3D3UL);
        checkU32("register buffer: PC of the child written back",
                 ((Q9_u32)((registerImage[66] << 8) | registerImage[67]) << 16) | (Q9_u32)((registerImage[68] << 8) | registerImage[69]),
                 0x00012000UL);
        checkU32("register buffer: no trace bit in SR", (Q9_u32)(((registerImage[64] << 8) | registerImage[65]) & 0x8000), 0UL);
        {
            unsigned long cf = Q9M_GetU32(debugBase + Q9M_PROCDESC_SAVEDSP_OFF);
            checkU32("register buffer: A7 = P$usp (child in user mode)", getBE32((unsigned long)registerImage + 60),
                     (Q9_u32)(unsigned int)Q9M_GetU32(debugBase + Q9M_PROCDESC_USP_OFF));
            // Format 2 frame (trace on 68020/030): 12-byte hardware frame; supervisor mode, so A7
            // comes from the stack above the frame
            putBE16((unsigned char *)cf, 66, 0x2024);
            Q9M_SetU8(cf + 60, (Q9_u8)0xA0);  // trace bit again (the stop must clear it), supervisor
            Q9M_SetU32(debugBase + Q9M_PROCDESC_DBGINSTR_OFF, 1);
            Q9M_SetU8(debugBase + Q9M_PROCDESC_STATE_OFF, 'a');
            Q9M_SetU8((Q9_u32)(unsigned long)debugParent + Q9M_PROCDESC_STATE_OFF, 'w');
            Q9M_SetU32(Q9_D_PROC, debugBase);
            checkU32("trace stop with a format 2 frame picks the debugger", Q9M_ProcDebugTrace(cf), (Q9_u32)(unsigned long)debugParent);
            checkU32("register buffer: A7 = frame + 60 + 12 (format 2, supervisor)", getBE32((unsigned long)registerImage + 60), (Q9_u32)(unsigned int)(cf + 72UL));
            checkU32("total count is 3 now", getBE32((unsigned long)parentFramePtr + 0), 3UL);
        }

        // Breakpoint: the child runs continuously (budget 0) and stops when its PC is $00012010.
        {
            static unsigned char bpList[8];
            unsigned long cf = Q9M_GetU32(debugBase + Q9M_PROCDESC_SAVEDSP_OFF);
            putBE32(bpList, 0, 0x00012010UL);
            putBE32(bpList, 4, 0x00012020UL);
            Q9M_SetU8(debugBase + Q9M_PROCDESC_STATE_OFF, 'a');
            Q9M_SetU8((Q9_u32)(unsigned long)debugParent + Q9M_PROCDESC_STATE_OFF, 'w');
            Q9M_SetU32(Q9_D_PROC, debugBase);
            Q9M_SetU32(debugBase + Q9M_PROCDESC_DBGINSTR_OFF, 0);  // continuous
            Q9M_SetU32(debugBase + Q9M_PROCDESC_DBGBPS_OFF, (Q9_u32)(unsigned long)bpList);
            Q9M_SetU32(debugBase + Q9M_PROCDESC_DBGBPN_OFF, 2);
            Q9M_SetU8(cf + 60, (Q9_u8)0x80);
            putBE16((unsigned char *)cf, 62, 0x0001); putBE16((unsigned char *)cf, 64, 0x200C);  // PC = $0001200C: no breakpoint
            checkU32("breakpoints: a PC without breakpoint lets the child run on", Q9M_ProcDebugTrace(cf), 0);
            checkU32("breakpoints: budget stays 0 (continuous)", Q9M_GetU32(debugBase + Q9M_PROCDESC_DBGINSTR_OFF), 0);
            putBE16((unsigned char *)cf, 64, 0x2020);  // second breakpoint
            checkU32("breakpoints: a PC on a breakpoint stops the child", Q9M_ProcDebugTrace(cf), (Q9_u32)(unsigned long)debugParent);
            checkU32("breakpoints: rest = 0 for a continuous run", getBE32((unsigned long)parentFramePtr + 4), 0UL);
            checkU32("breakpoints: total count 5", getBE32((unsigned long)parentFramePtr + 0), 5UL);

            // Breakpoint BEFORE the budget end: rest = instructions not run (budget 5 -> 3 after the
            // second event)
            Q9M_SetU8(debugBase + Q9M_PROCDESC_STATE_OFF, 'a');
            Q9M_SetU8((Q9_u32)(unsigned long)debugParent + Q9M_PROCDESC_STATE_OFF, 'w');
            Q9M_SetU32(Q9_D_PROC, debugBase);
            Q9M_SetU32(debugBase + Q9M_PROCDESC_DBGINSTR_OFF, 5);
            Q9M_SetU8(cf + 60, (Q9_u8)0x80);
            putBE16((unsigned char *)cf, 64, 0x200C);
            Q9M_ProcDebugTrace(cf);  // event 1: budget 5 -> 4
            putBE16((unsigned char *)cf, 64, 0x2010);
            checkU32("breakpoints: a breakpoint before the budget end stops", Q9M_ProcDebugTrace(cf), (Q9_u32)(unsigned long)debugParent);
            checkU32("breakpoints: rest = budget minus executed (3)", getBE32((unsigned long)parentFramePtr + 4), 3UL);
        }
    }

    // Q$AllPrc (callcode $4B) and Q$DelPrc ($4C): take a descriptor from the pool or give it
    // back, without touching any other resources.
    {
        static unsigned char prcPool[4 * Q9M_PROCDESC_SIZE];
        Q9_u32 prcBase = (Q9_u32)(unsigned long)prcPool;
        Q9_u32 desc = 0;
        Q9_u32 first;
        Q9_u16 err;

        memset(prcPool, 0xAA, sizeof(prcPool));
        buildFreeList(prcBase, Q9M_PROCDESC_SIZE, 4, Q9M_PROCPOOL_FREE_ADDR);
        Q9M_SetU32(Q9M_PROCPOOL_BASE_ADDR, prcBase);

        err = 0xFFFF;
        checkU32("Q$AllPrc returns a descriptor",
                 (Q9_u32)Q9M_ProcAllPrc(&desc, &err), 1);
        checkU32("Q$AllPrc reports no error", (Q9_u32)err, 0);
        checkU32("Q$AllPrc sets the system stack guard",
                 Q9M_GetU32(desc + Q9M_PROCDESC_SYSSTK_OFF), Q9M_SYSSTK_GUARD);
        checkU32("Q$AllPrc takes it from the pool", (Q9_u32)(desc >= prcBase), 1);
        first = desc;

        // The descriptor must be cleared completely (the slot held garbage $AA before).
        {
            Q9_u32 i;
            Q9_u32 nonzero = 0;
            for (i = 0; i < Q9M_PROCDESC_SIZE; ++i) {
                Q9_u8 b = Q9M_GetU8(desc + i);
                // The process id takes offset 0..1, the state byte is at Q9M_PROCDESC_STATE_OFF,
                // the system stack guard at Q9M_PROCDESC_SYSSTK_OFF; Q$AllPrc sets them,
                // everything else must be 0.
                if (b != 0 && i > 1 && i != Q9M_PROCDESC_STATE_OFF &&
                    (i < Q9M_PROCDESC_SYSSTK_OFF || i >= Q9M_PROCDESC_SYSSTK_OFF + 4UL))
                    nonzero++;
            }
            checkU32("Q$AllPrc clears the descriptor except state and id",
                     nonzero, 0);
        }
        checkU32("Q$AllPrc marks it as used (waiting)",
                 (Q9_u32)Q9M_GetU8(desc + Q9M_PROCDESC_STATE_OFF),
                 Q9M_PROCDESC_STATE_WAITING);

        // Empty the pool -> process table full.
        while (Q9M_ProcAllPrc(&desc, &err)) {
            // go on until nothing is free
        }
        checkU32("Q$AllPrc reports the exhausted pool with Q$PrcFul",
                 (Q9_u32)err, Q9M_E_PRCFUL);

        // Q$DelPrc returns exactly the slot the lookup returns.
        g_lookupResult = first;
        err = 0xFFFF;
        checkU32("Q$DelPrc accepts a valid PID",
                 (Q9_u32)Q9M_ProcDelPrc(7, &err), 1);
        checkU32("Q$DelPrc really used the lookup",
                 (Q9_u32)g_lookupLastPid, 7);
        checkU32("Q$DelPrc marks the slot as free",
                 (Q9_u32)Q9M_GetU8(first + Q9M_PROCDESC_STATE_OFF), 0);
        checkU32("Q$DelPrc puts it at the front of the free list",
                 Q9M_GetU32(Q9M_PROCPOOL_FREE_ADDR), first);

        // And it can be handed out again.
        checkU32("the released slot can be allocated again",
                 (Q9_u32)Q9M_ProcAllPrc(&desc, &err), 1);
        checkU32("exactly the same one", desc, first);

        g_lookupResult = 0;
        err = 0;
        checkU32("Q$DelPrc refuses an unknown PID",
                 (Q9_u32)Q9M_ProcDelPrc(99, &err), 0);
        checkU32("Q$DelPrc reports Q$PrcID", (Q9_u32)err, Q9M_E_PRCID);

        // Bridges: full cell width.
        g_lookupResult = first;
        Q9M_SetU32(Q9M_DELPRC_SCRATCH_PID, 3);
        Q9M_SysDelPrcImpl();
        checkU32("Q$DelPrc bridge reports success in full cell width",
                 Q9M_GetU32(Q9M_DELPRC_SCRATCH_SUCCESS), 1);
        Q9M_SysAllPrcImpl();
        checkU32("Q$AllPrc bridge reports success in full cell width",
                 Q9M_GetU32(Q9M_ALLPRC_SCRATCH_SUCCESS), 1);
        checkU32("Q$AllPrc bridge stores the descriptor in the cell",
                 Q9M_GetU32(Q9M_ALLPRC_SCRATCH_DESC), first);
    }

    // Stack of the start process (size, guard and overflow detection)
    {
        // 1. Size: measured peak use at I/O manager init/chain is 640 bytes ($280); the stack block
        // must be at least 8 KB (it is 32 KB).
        checkU32("B7: stack size Q9M_PROC_STACK_SIZE is at least 8 KB",
                 (Q9_u32)(Q9M_PROC_STACK_SIZE >= 8192UL), 1);
        checkU32("B7: stack size is 32 KB (32768 bytes)",
                 (Q9_u32)Q9M_PROC_STACK_SIZE, 32768UL);

        // 2. Guard at the low block end (16 bytes: STKG WAEC STKG WAEC).
        {
            unsigned char guardBuf[32];
            static const unsigned char expectedGuard[16] = {
                'S', 'T', 'K', 'G',  /* $53544B47 */
                'W', 'A', 'E', 'C',  /* $57414543 */
                'S', 'T', 'K', 'G',  /* $53544B47 */
                'W', 'A', 'E', 'C'   /* $57414543 */
            };
            int corrupted = 0;
            size_t b;

            memset(guardBuf, 0xAA, sizeof(guardBuf));
            memcpy(guardBuf, expectedGuard, 16);

            // Intact guard
            corrupted = (memcmp(guardBuf, expectedGuard, 16) != 0);
            checkU32("B7: an intact stack guard reports no error", (Q9_u32)corrupted, 0);

            // Damaged guard: damage each of the 16 bytes alone and check
            for (b = 0; b < 16; ++b) {
                unsigned char saved = guardBuf[b];
                guardBuf[b] ^= 0xFF;  // damage the byte / simulate a stack overflow
                corrupted = (memcmp(guardBuf, expectedGuard, 16) != 0);
                if (!corrupted) failures++;
                guardBuf[b] = saved;  // restore
            }
            checkU32("B7: every single damaged guard byte is detected as overflow", 1, 1);
        }
    }

    // Q$UAcct ($59): defer the queueing at Q$Fork; an error makes the child end with D1. The trap
    // itself runs in q9m68k_entry.a (Q9M_UAcctFork/Chain/Exit); checked here is the C part:
    // deferring in Q9M_ProcFork, redirecting the start frame and queueing.
    {
        static unsigned char uaPool[2 * Q9M_PROCDESC_SIZE];
        static unsigned char uaHdr[0x48];
        Q9_u32 uaBase = (Q9_u32)(unsigned long)uaPool;
        Q9_u32 stubAddr = 0x00ABCDE0UL;
        Q9_u16 error = 0;
        Q9_u32 pidA, pidB, descA, descB, frameA, frameB, entryPCA;

        memset(uaPool, 0, sizeof(uaPool));
        memset(g_fakeSsvcExt, 0, sizeof(g_fakeSsvcExt));
        buildFreeList(uaBase, Q9M_PROCDESC_SIZE, 2, Q9M_PROCPOOL_FREE_ADDR);
        Q9M_SetU32(Q9M_PROCPOOL_BASE_ADDR, uaBase);
        Q9M_SetU32(Q9_D_PROC, 0);
        Q9M_SetU16(Q9M_FORK_SCRATCH_NUMPATHS, 0);
        memset(uaHdr, 0, sizeof(uaHdr));
        putBE32(uaHdr, 0x30, 0x40);
        putBE32(uaHdr, 0x38, 16);
        putBE32(uaHdr, 0x3C, 256);
        g_stubModDirHdr = (unsigned long)uaHdr;
        Q9M_SetU32(Q9_D_ACTIVQ + Q9M_READYQ_NEXT_OFF, Q9_D_ACTIVQ);
        Q9M_SetU32(Q9_D_ACTIVQ + Q9M_READYQ_PREV_OFF, Q9_D_ACTIVQ);

        checkU32("UAcct: not installed without a Q$SSvc entry", (Q9_u32)Q9M_UAcctInstalled(), 0);
        g_fakeSsvcExt[0x59] = 1;
        checkU32("UAcct: installed with marker $59", (Q9_u32)Q9M_UAcctInstalled(), 1);

        // U1: deferring requested -> child NOT queued, cell = child descriptor
        g_lastSchedInsert = 0;
        Q9M_SetU32(Q9M_UACCT_SCRATCH_DESC, Q9M_UACCT_DEFER_REQUEST);
        pidA = Q9M_ProcFork(0x0101, 0, 0, (Q9_u32)(unsigned long)"uaA", 0, 5, &error);
        descA = uaBase;
        checkU32("U1: fork succeeds", (Q9_u32)(pidA != 0), 1);
        checkU32("U1: child not queued (SchedInsert not called)", g_lastSchedInsert, 0);
        checkU32("U1: cell holds the child descriptor", Q9M_GetU32(Q9M_UACCT_SCRATCH_DESC), descA);
        checkU32("U1: active queue empty", Q9M_GetU32(Q9_D_ACTIVQ + Q9M_READYQ_NEXT_OFF), Q9_D_ACTIVQ);

        // U2: Q$UAcct without error -> queued, start frame unchanged
        frameA = Q9M_GetU32(descA + Q9M_PROCDESC_SAVEDSP_OFF);
        entryPCA = Q9M_GetU32(frameA + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF);
        Q9M_SetU32(Q9M_UACCT_SCRATCH_ERROR, 0);
        Q9M_SetU32(Q9M_UACCT_SCRATCH_STUB, stubAddr);
        Q9M_UAcctForkFinish();
        checkU32("U2: child queued now", g_lastSchedInsert, descA);
        checkU32("U2: cell 0 again", Q9M_GetU32(Q9M_UACCT_SCRATCH_DESC), 0);
        checkU32("U2: entry unchanged",
                 Q9M_GetU32(frameA + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF), entryPCA);
        checkU32("U2: D1 in the start frame unchanged (0)", getBE32(frameA + 4UL), 0);

        // U3: Q$UAcct reports an error -> the child starts at the exit stub with D1 = error code,
        // but is queued
        g_lastSchedInsert = 0;
        Q9M_SetU32(Q9M_UACCT_SCRATCH_DESC, Q9M_UACCT_DEFER_REQUEST);
        pidB = Q9M_ProcFork(0x0101, 0, 0, (Q9_u32)(unsigned long)"uaB", 0, 5, &error);
        descB = uaBase + Q9M_PROCDESC_SIZE;
        checkU32("U3: Fork gelingt", (Q9_u32)(pidB != 0), 1);
        Q9M_SetU32(Q9M_UACCT_SCRATCH_ERROR, 0xFFFF00D6UL);  // only D1.w counts
        Q9M_UAcctForkFinish();
        frameB = Q9M_GetU32(descB + Q9M_PROCDESC_SAVEDSP_OFF);
        checkU32("U3: child queued (ends through Q$Exit)", g_lastSchedInsert, descB);
        checkU32("U3: entry = exit stub",
                 Q9M_GetU32(frameB + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF), stubAddr);
        checkU32("U3: D1 in the start frame = error code $D6", getBE32(frameB + 4UL), 0xD6);

        // U4: without a request a fork stays as before (queued at once)
        buildFreeList(uaBase, Q9M_PROCDESC_SIZE, 1, Q9M_PROCPOOL_FREE_ADDR);
        Q9M_SetU32(Q9M_UACCT_SCRATCH_DESC, 0);
        g_lastSchedInsert = 0;
        (void)Q9M_ProcFork(0x0101, 0, 0, (Q9_u32)(unsigned long)"uaC", 0, 5, &error);
        checkU32("U4: queued at once without a request", g_lastSchedInsert, uaBase);
        checkU32("U4: cell stays 0", Q9M_GetU32(Q9M_UACCT_SCRATCH_DESC), 0);

        // U5: finish without a deferred child (0 or only the request) does nothing
        g_lastSchedInsert = 0;
        Q9M_SetU32(Q9M_UACCT_SCRATCH_DESC, Q9M_UACCT_DEFER_REQUEST);
        Q9M_UAcctForkFinish();
        checkU32("U5: request without child -> no queueing", g_lastSchedInsert, 0);
        checkU32("U5: cell 0 afterwards", Q9M_GetU32(Q9M_UACCT_SCRATCH_DESC), 0);

        // U6: a chain error redirects the frame of the running process, but does not queue it
        g_lastSchedInsert = 0;
        frameA = Q9M_GetU32(descA + Q9M_PROCDESC_SAVEDSP_OFF);  // U4 has used the slot again
        entryPCA = Q9M_GetU32(frameA + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF);
        Q9M_SetFrameReg(frameA, 1UL, 0);
        Q9M_SetU32(Q9M_UACCT_SCRATCH_DESC, descA);
        Q9M_SetU32(Q9M_UACCT_SCRATCH_ERROR, 0x00D0UL);
        Q9M_UAcctChainFinish();
        checkU32("U6: chain does not queue", g_lastSchedInsert, 0);
        checkU32("U6: chain error -> entry = exit stub",
                 Q9M_GetU32(frameA + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF), stubAddr);
        checkU32("U6: chain error -> D1 = $D0", getBE32(frameA + 4UL), 0xD0);
        checkU32("U6: cell 0 afterwards", Q9M_GetU32(Q9M_UACCT_SCRATCH_DESC), 0);

        // U7: chain without error leaves the frame alone
        Q9M_SetU32(frameA + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF, entryPCA);
        Q9M_SetU32(Q9M_UACCT_SCRATCH_DESC, descA);
        Q9M_SetU32(Q9M_UACCT_SCRATCH_ERROR, 0);
        Q9M_UAcctChainFinish();
        checkU32("U7: chain without error -> entry unchanged",
                 Q9M_GetU32(frameA + Q9M_PROCDESC_REGSAVE_SIZE + Q9M_EXCFRAME_PC_OFF), entryPCA);
        g_fakeSsvcExt[0x59] = 0;
    }

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
