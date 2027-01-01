//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_moddir.c
//
// Description:  Host test of q9m68k_moddir.c: module directory (add, link, unlink, unload),
//               Q$VModul input checks, Q$CRC, Q$SetCRC, Q$GModDr and Q$DatMod. Header checks are
//               simple fakes (tested elsewhere); the directory cells are redirected to test buffers
//               before the include.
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
// 26-12-13| 0.11| Q$GModDr records: module header and link count of the first module      | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <string.h>

static unsigned char g_fakeGlobals[0x2000];

#define Q9_D_MODDIR             ((unsigned long)(g_fakeGlobals + 0x000))
#define Q9_D_MODDIR_END         ((unsigned long)(g_fakeGlobals + 0x008))
#define Q9M_MODDIR_FREE_ADDR    ((unsigned long)(g_fakeGlobals + 0x010))
#define Q9M_MODDIR_HEAD_ADDR    ((unsigned long)(g_fakeGlobals + 0x018))
// Kept 0 (see main): 0 means "limit unknown, do not check".
#define Q9_D_TOTRAM             ((unsigned long)(g_fakeGlobals + 0x020))
// Q$VModul/Q$DatMod store their results here (else the real kernel address $1650).
#define Q9M_VMODUL_RETBUF       ((unsigned long)(g_fakeGlobals + 0x100))
// Q$Link search diagnostics (else the kernel diagnostic cell $154180); 16 bytes apart on this host.
#define Q9M_FLINK_DIAG_ITER     ((unsigned long)(g_fakeGlobals + 0x200))
#define Q9M_FLINK_DIAG_SLOT     ((unsigned long)(g_fakeGlobals + 0x210))
#define Q9M_FLINK_DIAG_HEADER   ((unsigned long)(g_fakeGlobals + 0x220))
#define Q9M_FLINK_DIAG_GUARD    ((unsigned long)(g_fakeGlobals + 0x230))
#define Q9M_FLINK_BRIDGE_DESIRED ((unsigned long)(g_fakeGlobals + 0x240))
#define Q9M_FLINK_BRIDGE_NAME    ((unsigned long)(g_fakeGlobals + 0x250))
#define Q9M_FLINK_BRIDGE_SLOT    ((unsigned long)(g_fakeGlobals + 0x260))

// Really 4/8/10/12 bytes apart; widened to 32-byte slots on this host (Q9_u32 has 8 bytes).
#define Q9M_MODDIR_NEXT_OFF     0x00UL
#define Q9M_MODDIR_HDRPTR_OFF   0x08UL
#define Q9M_MODDIR_TYLANG_OFF   0x10UL
#define Q9M_MODDIR_ATTREV_OFF   0x12UL
#define Q9M_MODDIR_LINKCNT_OFF  0x14UL
#define Q9M_MODDIR_FLAGS_OFF    0x16UL
#define Q9M_TEST_SLOT_SIZE      32UL
// Q$GModDr writes whole records: the same widened size here, fields 8 bytes apart.
#define Q9M_MODDIR_ENTRY_BYTES  32UL
#define Q9M_GMODDR_MPTR_OFF     0x00UL
#define Q9M_GMODDR_GROUP_OFF    0x08UL
#define Q9M_GMODDR_STATIC_OFF   0x10UL
#define Q9M_GMODDR_LINK_OFF     0x18UL
#define Q9M_GMODDR_MCHK_OFF     0x1AUL

typedef unsigned long  Q9_u32;
typedef unsigned char  Q9_u8;

// Simple fakes instead of q9m68k_modcheck.c: sync word only, no CRC (not the subject here).
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_CheckSyncWord
// Description:  Fake: checks only the sync word.
// Parameter:    const Q9_u8 *addr
//               Q9_u32 availableLen
// Return:       int
//-------------------------------------------------------------------------------------------------
static int Q9M_CheckSyncWord(const Q9_u8 *addr, Q9_u32 availableLen)
{
    if (addr == 0 || availableLen < 2)
        return 0;
    return (addr[0] == 0x4A && addr[1] == 0xFC) ? 1 : 0;
}
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ValidModuleHeader
// Description:  Fake: same as the sync word check.
// Parameter:    const Q9_u8 *addr
//               Q9_u32 availableLen
// Return:       int
//-------------------------------------------------------------------------------------------------
static int Q9M_ValidModuleHeader(const Q9_u8 *addr, Q9_u32 availableLen)
{
    return Q9M_CheckSyncWord(addr, availableLen);
}

// Memory trace stubs (q9m68k_debug.c): diagnostics only.
void Q9M_MemTraceSetModule(unsigned long header) { (void)header; }  // stub
void Q9M_MemTraceClearModule(void) {}  // stub
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_MemTraceEmit
// Description:  Stub: does nothing.
// Parameter:    unsigned long operation
//               unsigned long requested
//               unsigned long address
//               unsigned long size
//               unsigned long error
//               unsigned long freeHead
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_MemTraceEmit(unsigned long operation,
                      unsigned long requested,
                      unsigned long address,
                      unsigned long size,
                      unsigned long error,
                      unsigned long freeHead)
{
    (void)operation; (void)requested; (void)address;
    (void)size; (void)error; (void)freeHead;
}

// Arena stubs (tested in test_q9m68k_arena.c): a simple bump allocator is enough here.
static unsigned char g_datmodArena[8192];
static unsigned long g_datmodNext;
static int g_freeMemCalls;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AllocMem
// Description:  Stub: bump allocator in a static array.
// Parameter:    unsigned long size
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_AllocMem(unsigned long size)
{
    unsigned long a;
    if (g_datmodNext + size > sizeof(g_datmodArena))
        return 0;
    a = (unsigned long)(g_datmodArena + g_datmodNext);
    g_datmodNext += size;
    return a;
}
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_FreeMem
// Description:  Stub: counts releases.
// Parameter:    unsigned long addr
//               unsigned long size
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_FreeMem(unsigned long addr, unsigned long size)
{
    (void)addr; (void)size; g_freeMemCalls++;
}

#include "q9m68k_moddir.c"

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
        printf("[OK]   %-60s = %lu\n", label, (unsigned long)got);
    } else {
        printf("[FAIL] %-60s = %lu (expected %lu)\n", label, (unsigned long)got, (unsigned long)want);
        failures++;
    }
}

// Builds a minimal module header in buf: sync ($4AFC), size, name (NUL terminated at nameOff),
// type/language and revision (offset $15). buf must hold at least $30 bytes.
//-------------------------------------------------------------------------------------------------
// Function:     buildHeader
// Description:  Builds a minimal module header.
// Parameter:    Q9_u8 *buf
//               Q9_u32 bufSize
//               Q9_u32 moduleSize
//               const char *name
//               Q9_u16 tyLang
//               Q9_u8 rev
// Return:       void
//-------------------------------------------------------------------------------------------------
static void buildHeader(Q9_u8 *buf, Q9_u32 bufSize, Q9_u32 moduleSize,
                         const char *name, Q9_u16 tyLang, Q9_u8 rev)
{
    Q9_u32 nameOff = 0x20;  // fixed, far enough behind the standard header
    Q9_u32 i;

    memset(buf, 0, bufSize);
    buf[0x00] = 0x4A; buf[0x01] = 0xFC;  // sync
    buf[0x04] = (Q9_u8)(moduleSize >> 24); buf[0x05] = (Q9_u8)(moduleSize >> 16);
    buf[0x06] = (Q9_u8)(moduleSize >> 8);  buf[0x07] = (Q9_u8)moduleSize;
    buf[0x0C] = 0; buf[0x0D] = 0; buf[0x0E] = 0; buf[0x0F] = (Q9_u8)nameOff;  // name offset (small, fits one byte)
    buf[0x12] = (Q9_u8)(tyLang >> 8);
    buf[0x13] = (Q9_u8)tyLang;
    buf[0x15] = rev;

    for (i = 0; name[i] != 0 && nameOff + i < bufSize - 1; i++)
        buf[nameOff + i] = (Q9_u8)name[i];
    buf[nameOff + i] = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    static Q9_u8 modInit[64];
    static Q9_u8 modFoo[64];
    static Q9_u8 modInitRev2[64];
    static Q9_u8 bootList[3 * 8 + 4];  // 3 regions + terminator
    static Q9_u8 region[3 * 64];  // one region with 3 modules
    unsigned char sealed[sizeof(region)];
    Q9_u32 i;

    memset(g_fakeGlobals, 0xCC, sizeof(g_fakeGlobals));
    memset(bootList, 0, sizeof(bootList));

    // Q$VModul must not pass untrusted input to the header check: null pointer and too short
    // buffers are refused early with $CD.
    {
        Q9_u16 error = 0;
        checkU32("Q$VModul refuses a null pointer",
                 Q9M_ModDirValidateAndAdd((const Q9_u8 *)0, 0, &error), 0);
        checkU32("Q$VModul null pointer error == $CD", error, 0x00CD);
        error = 0;
        checkU32("Q$VModul refuses a too short buffer",
                 Q9M_ModDirValidateAndAdd((const Q9_u8 *)g_fakeGlobals, 2, &error), 0);
        checkU32("Q$VModul length error == $CD", error, 0x00CD);
    }

    // Free list over 8 slots built by hand (as Q9M_BuildFreeList in q9m68k_tables.c, not linked
    // here).
    {
        static Q9_u8 pool[8 * Q9M_TEST_SLOT_SIZE];
        Q9_u32 base = (Q9_u32)(unsigned long)pool;

        memset(pool, 0, sizeof(pool));
        for (i = 0; i < 7; i++)
            Q9M_SetU32(base + i * Q9M_TEST_SLOT_SIZE, base + (i + 1) * Q9M_TEST_SLOT_SIZE);
        Q9M_SetU32(base + 7 * Q9M_TEST_SLOT_SIZE, 0);
        Q9M_SetU32(Q9M_MODDIR_FREE_ADDR, base);
        Q9M_SetU32(Q9M_MODDIR_HEAD_ADDR, 0);
    }

    // Region: three valid test modules in a row ("init" rev 1, "foo" rev 1, "init" rev 2): finds
    // several modules and checks the revision tiebreak for the same name.
    buildHeader(region + 0 * 64, 64, 64, "init", 0x0C01, 1);
    buildHeader(region + 1 * 64, 64, 64, "foo",  0x0C01, 1);
    buildHeader(region + 2 * 64, 64, 64, "init", 0x0C01, 2);
    for (i = 0; i < sizeof(region); i += 64) {
        Q9_u16 error = 0;
        checkU32("seal fixture module", Q9M_ModSetCRC((Q9_u32)(unsigned long)(region + i), &error), 1);
    }
    memcpy(sealed, region, sizeof(region));

    // Q9M_ModDirPopulateFromBootList cannot be tested end to end: boot list entries are 4-byte
    // addresses, and host buffers are often above 4 GB. So the directory logic (add, link by
    // name, unlink by header) is tested directly.
    (void)bootList;

    // Case 1: add three valid test modules directly.
    checkU32("Q9M_ModDirAdd(modInit rev 1) returns a slot (!= 0)",
             (Q9_u32)(Q9M_ModDirAdd(region + 0 * 64) != 0), 1);
    checkU32("Q9M_ModDirAdd(modFoo) returns a slot (!= 0)",
             (Q9_u32)(Q9M_ModDirAdd(region + 1 * 64) != 0), 1);
    checkU32("Q9M_ModDirAdd(modInit rev 2) returns a slot (!= 0)",
             (Q9_u32)(Q9M_ModDirAdd(region + 2 * 64) != 0), 1);

    // Case 2: Q$Link("init", any type) must return the HIGHER revision (2), not the first found.
    {
        Q9_u32 hdr = Q9M_ModDirLinkByName(0, "init");
        checkU32("Q$Link(\"init\") finds a match (not 0)", (Q9_u32)(hdr != 0), 1);
        checkU32("Q$Link(\"init\") picks the HIGHER revision (modInitRev2)",
                 hdr, (Q9_u32)(unsigned long)(region + 2 * 64));
        (void)modInit; (void)modFoo; (void)modInitRev2;
    }

    // Case 3: Q$Link("foo"): another name, must find the second candidate.
    checkU32("Q$Link(\"foo\") finds the right module",
             Q9M_ModDirLinkByName(0, "foo"), (Q9_u32)(unsigned long)(region + 1 * 64));

    // Case 4: Q$Link with a name that does not exist must return 0 (module not found).
    checkU32("Q$Link(\"missing\") returns 0", Q9M_ModDirLinkByName(0, "missing"), 0);

    // Case 5: a type filter matching NO entry must return 0 too, even if the name exists.
    checkU32("Q$Link(\"init\", wrong type filter) returns 0",
             Q9M_ModDirLinkByName(0x0D01, "init"), 0);

    // Case 5b: type and language are filtered SEPARATELY, each "0 = any". The descriptor ->
    // driver -> file manager chain links with $F00/$E00/$D00 against modules of language $01,
    // so an exact word compare would fail. The test modules carry $0C01:
    //   - filter $0C00 (type fits, language any)   -> MUST find
    //   - filter $0001 (type any, language fits)   -> MUST find
    //   - filter $0C02 (type fits, language not)   -> must NOT find
    //   - filter $0E00 (type does not fit)         -> must NOT find
    checkU32("Q$Link(\"foo\", filter $0C00: type fits, any language) finds the module",
             Q9M_ModDirLinkByName(0x0C00, "foo"), (Q9_u32)(unsigned long)(region + 1 * 64));
    checkU32("Q$Link(\"foo\", filter $0001: any type, language fits) finds the module",
             Q9M_ModDirLinkByName(0x0001, "foo"), (Q9_u32)(unsigned long)(region + 1 * 64));
    checkU32("Q$Link(\"foo\", filter $0C02: wrong language) returns 0",
             Q9M_ModDirLinkByName(0x0C02, "foo"), 0);
    checkU32("Q$Link(\"foo\", filter $0E00: wrong type) returns 0",
             Q9M_ModDirLinkByName(0x0E00, "foo"), 0);

    // Case 6: Q$UnLink must remove the header found by Q$Link (link count to 0 by exactly one
    // Q$Link above); afterwards Q$Link("init") only finds the remaining revision 1.
    checkU32("Q$UnLink(modInitRev2) finds the entry (0 = success)",
             Q9M_ModDirUnlinkByHeader((Q9_u32)(unsigned long)(region + 2 * 64)), 0);
    checkU32("Q$Link(\"init\") then finds rev 1 only",
             Q9M_ModDirLinkByName(0, "init"), (Q9_u32)(unsigned long)(region + 0 * 64));

    // Case 7: Q$UnLink on a header NOT in the directory (e.g. already removed) must fail cleanly.
    checkU32("Q$UnLink(already removed module) fails cleanly (1)",
             Q9M_ModDirUnlinkByHeader((Q9_u32)(unsigned long)(region + 2 * 64)), 1);

    // Q$UnLoad (callcode $1D): must pick the same match as Q$Link and lower the same count as
    // Q$UnLink, without raising it first.
    {
        Q9_u16 err;
        Q9_u32 slot;
        Q9_u32 before;

        // Setup: link "foo" and read the count.
        checkU32("Q$Link(\"foo\") as setup",
                 Q9M_ModDirLinkByName(0, "foo") != 0, 1);
        slot = Q9M_ModDirFindSlotByName(0, "foo", 1);
        checkU32("the search finds \"foo\"", slot != 0, 1);
        before = Q9M_ModDirGetU16(slot + Q9M_MODDIR_LINKCNT_OFF);

        err = 0xFFFF;
        checkU32("Q$UnLoad(\"foo\") reports success",
                 Q9M_ModDirUnloadByName(0, "foo", &err), 1);
        checkU32("Q$UnLoad reports no error", (Q9_u32)err, 0);
        checkU32("Q$UnLoad lowers the link count by exactly one",
                 (Q9_u32)Q9M_ModDirGetU16(slot + Q9M_MODDIR_LINKCNT_OFF),
                 before - 1);

        err = 0;
        checkU32("Q$UnLoad on an unknown module fails",
                 Q9M_ModDirUnloadByName(0, "notthere", &err), 0);
        checkU32("Q$UnLoad reports $DD (module not found)", (Q9_u32)err, 0x00DDU);

        err = 0;
        checkU32("Q$UnLoad with a null name pointer fails",
                 Q9M_ModDirUnloadByName(0, 0, &err), 0);
        checkU32("Q$UnLoad reports $DD for it too", (Q9_u32)err, 0x00DDU);

        // A wrong type filter must NOT hit the same name (same filter rule as Q$Link).
        err = 0;
        checkU32("Q$UnLoad with a non-matching type filter misses",
                 Q9M_ModDirUnloadByName(0x0101, "foo", &err), 0);
    }

    // Q$Link/Q$UnLink count symmetry.
    {
        Q9_u32 slot;
        Q9_u32 hdrAddr;
        Q9_u16 cnt0, cnt1, cnt2;

        slot = Q9M_ModDirFindSlotByName(0, "foo", 1);
        checkU32("B5: setup: module \"foo\" is in the directory", (Q9_u32)(slot != 0), 1);
        hdrAddr = Q9M_GetU32(slot + Q9M_MODDIR_HDRPTR_OFF);
        cnt0 = Q9M_ModDirGetU16(slot + Q9M_MODDIR_LINKCNT_OFF);

        // 1. The Q$Link search bridge (Q9M_SysFLinkSearchImpl) must raise the link count
        Q9M_SetU32(Q9M_FLINK_BRIDGE_DESIRED, 0);
        Q9M_SetU32(Q9M_FLINK_BRIDGE_NAME, (Q9_u32)(unsigned long)"foo");
        checkU32("B5: Q9M_SysFLinkSearchImpl finds the slot of \"foo\"",
                 Q9M_SysFLinkSearchImpl(), slot);
        cnt1 = Q9M_ModDirGetU16(slot + Q9M_MODDIR_LINKCNT_OFF);
        checkU32("B5: Q9M_SysFLinkSearchImpl raises the link count by exactly 1",
                 (Q9_u32)cnt1, (Q9_u32)(cnt0 + 1));

        // 2. Q$UnLink (Q9M_ModDirUnlinkByHeader) must lower the link count
        checkU32("B5: Q9M_ModDirUnlinkByHeader reports success (0)",
                 Q9M_ModDirUnlinkByHeader(hdrAddr), 0);
        cnt2 = Q9M_ModDirGetU16(slot + Q9M_MODDIR_LINKCNT_OFF);
        checkU32("B5: Q9M_ModDirUnlinkByHeader restores the original count (symmetry)",
                 (Q9_u32)cnt2, (Q9_u32)cnt0);

        // 3. A permanent module must NOT be removed at count 0
        Q9M_ModDirMarkPermanent(slot);
        while (Q9M_ModDirGetU16(slot + Q9M_MODDIR_LINKCNT_OFF) > 0) {
            Q9M_ModDirUnlinkByHeader(hdrAddr);
        }
        checkU32("B5: permanent entry has count 0",
                 (Q9_u32)Q9M_ModDirGetU16(slot + Q9M_MODDIR_LINKCNT_OFF), 0);
        checkU32("B5: permanent entry stays in the directory at count 0",
                 Q9M_ModDirFindSlotByName(0, "foo", 1), slot);
    }

    // Q$CRC (callcode $17). The CRC over a real built module, including its own three CRC
    // bytes, must give the constant $00800FE3. The bytes below are a snapshot of a built module;
    // the statement holds for exactly these bytes.
    {
        static const unsigned char realModule[] = {
    0x4A, 0xFC, 0x00, 0x01, 0x00, 0x00, 0x00, 0xA6, 0x00, 0x01, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x48, 0x05, 0x55, 0x01, 0x01, 0x00, 0x01, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xB1, 0xB9,
    0x00, 0x00, 0x00, 0x52, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04,
    0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x92, 0x00, 0x00, 0x00, 0x9A,
    0x68, 0x65, 0x6C, 0x6C, 0x6F, 0x73, 0x76, 0x63, 0x00, 0x00, 0x70, 0x01,
    0x22, 0x3C, 0x00, 0x00, 0x00, 0x21, 0x41, 0xFA, 0x00, 0x14, 0x4E, 0x40,
    0x00, 0x8C, 0x65, 0x00, 0x00, 0x08, 0x72, 0x00, 0x4E, 0x40, 0x00, 0x06,
    0x4E, 0x40, 0x00, 0x06, 0x48, 0x61, 0x6C, 0x6C, 0x6F, 0x20, 0x61, 0x75,
    0x73, 0x20, 0x65, 0x69, 0x6E, 0x65, 0x6D, 0x20, 0x65, 0x63, 0x68, 0x74,
    0x65, 0x6E, 0x20, 0x50, 0x72, 0x6F, 0x67, 0x72, 0x61, 0x6D, 0x6D, 0x21,
    0x0D, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x8F, 0xFF, 0x92,
        };
        static unsigned char patched[sizeof(realModule)];
        Q9_u32 accum;
        Q9_u32 half;
        unsigned i;

        accum = Q9M_CrcAccumulate(0xFFFFFFFFUL,
                                  (Q9_u32)(unsigned long)realModule,
                                  (Q9_u32)sizeof(realModule));
        checkU32("Q$CRC over a real module gives the CRC constant", accum, 0x00800FE3UL);

        // The accumulator may be carried over several calls: split in two it must give the same.
        half = Q9M_CrcAccumulate(0xFFFFFFFFUL,
                                 (Q9_u32)(unsigned long)realModule, 100);
        half = Q9M_CrcAccumulate(half,
                                 (Q9_u32)(unsigned long)(realModule + 100),
                                 (Q9_u32)sizeof(realModule) - 100);
        checkU32("Q$CRC can be carried over several calls", half, accum);

        checkU32("Q$CRC over 0 bytes leaves the accumulator unchanged",
                 Q9M_CrcAccumulate(0x00123456UL, (Q9_u32)(unsigned long)realModule, 0),
                 0x00123456UL);

        for (i = 0; i < sizeof(realModule); ++i)
            patched[i] = realModule[i];
        patched[40] ^= 0x01;
        checkU32("Q$CRC detects a single flipped bit",
                 Q9M_CrcAccumulate(0xFFFFFFFFUL,
                                   (Q9_u32)(unsigned long)patched,
                                   (Q9_u32)sizeof(patched)) != 0x00800FE3UL,
                 1);
    }

    // Q$SetCRC (callcode $26): sets header parity AND CRC again. A deliberately broken module is
    // repaired so that Q$CRC over the whole module gives the constant again and the XOR of all
    // header words gives $FFFF: the two conditions module tools check.
    {
        static unsigned char mod[0x40];
        Q9_u16 err;
        Q9_u32 parity;
        Q9_u32 k;

        memset(mod, 0, sizeof(mod));
        mod[0x00] = 0x4A; mod[0x01] = 0xFC;  // sync
        mod[0x04] = 0; mod[0x05] = 0; mod[0x06] = 0; mod[0x07] = sizeof(mod);
        mod[0x30] = 'x'; mod[0x31] = 'y';  // some module body
        mod[0x3A] = 0x5A;

        err = 0xFFFF;
        checkU32("Q$SetCRC accepts a valid module image",
                 Q9M_ModSetCRC((Q9_u32)(unsigned long)mod, &err), 1);
        checkU32("Q$SetCRC reports no error", (Q9_u32)err, 0);

        parity = 0;
        for (k = 0; k < 0x30UL; k += 2)
            parity ^= ((Q9_u32)mod[k] << 8) | (Q9_u32)mod[k + 1];
        checkU32("Q$SetCRC restores the header parity", parity, 0xFFFFUL);

        checkU32("Q$SetCRC makes the module CRC valid",
                 Q9M_CrcAccumulate(0xFFFFFFFFUL, (Q9_u32)(unsigned long)mod,
                                   (Q9_u32)sizeof(mod)),
                 0x00800FE3UL);

        // After a change in the body it must work again.
        mod[0x35] = 0x77;
        checkU32("Q$SetCRC can be repeated after a change",
                 Q9M_ModSetCRC((Q9_u32)(unsigned long)mod, &err), 1);
        checkU32("Q$SetCRC restores the CRC afterwards",
                 Q9M_CrcAccumulate(0xFFFFFFFFUL, (Q9_u32)(unsigned long)mod,
                                   (Q9_u32)sizeof(mod)),
                 0x00800FE3UL);

        // Only sync and size are checked.
        mod[0x00] = 0x00;
        err = 0;
        checkU32("Q$SetCRC refuses a missing sync word",
                 Q9M_ModSetCRC((Q9_u32)(unsigned long)mod, &err), 0);
        checkU32("Q$SetCRC reports $CD", (Q9_u32)err, 0x00CDU);
        mod[0x00] = 0x4A;

        mod[0x07] = 0x10;  // size smaller than header + CRC
        err = 0;
        checkU32("Q$SetCRC refuses an impossible module size",
                 Q9M_ModSetCRC((Q9_u32)(unsigned long)mod, &err), 0);
        checkU32("Q$SetCRC reports $CD for it too", (Q9_u32)err, 0x00CDU);

        err = 0;
        checkU32("Q$SetCRC refuses an odd module address",
                 Q9M_ModSetCRC((Q9_u32)(unsigned long)mod + 1, &err), 0);
        err = 0;
        checkU32("Q$SetCRC refuses the null pointer",
                 Q9M_ModSetCRC(0, &err), 0);
    }

    // Q$GModDr (callcode $1A): copies the directory out, cut to whole entries.
    {
        static unsigned char buf[8 * Q9M_TEST_SLOT_SIZE];
        Q9_u32 copied;
        Q9_u32 entries;
        Q9_u32 slot;

        // Expected entry count counted from the active list.
        entries = 0;
        for (slot = Q9M_GetU32(Q9M_MODDIR_HEAD_ADDR); slot != 0;
             slot = Q9M_GetU32(slot + Q9M_MODDIR_NEXT_OFF))
            entries++;

        memset(buf, 0xEE, sizeof(buf));
        copied = Q9M_ModDirCopyOut((Q9_u32)(unsigned long)buf, sizeof(buf));
        checkU32("Q$GModDr copies every directory entry",
                 copied, entries * Q9M_MODDIR_ENTRY_BYTES);
        // OS-9 record: module header first (not the kernel's chain pointer), link count.
        slot = Q9M_GetU32(Q9M_MODDIR_HEAD_ADDR);
        if (slot != 0) {
            Q9_u32 record = (Q9_u32)(unsigned long)buf;
            checkU32("Q$GModDr md_mptr is the module header",
                     Q9M_GetU32(record + Q9M_GMODDR_MPTR_OFF),
                     Q9M_GetU32(slot + Q9M_MODDIR_HDRPTR_OFF));
            checkU32("Q$GModDr md_group is the module itself",
                     Q9M_GetU32(record + Q9M_GMODDR_GROUP_OFF),
                     Q9M_GetU32(slot + Q9M_MODDIR_HDRPTR_OFF));
            checkU32("Q$GModDr md_static is 0", Q9M_GetU32(record + Q9M_GMODDR_STATIC_OFF), 0);
            checkU32("Q$GModDr md_link is the link count",
                     Q9M_ModDirGetU16(record + Q9M_GMODDR_LINK_OFF),
                     Q9M_ModDirGetU16(slot + Q9M_MODDIR_LINKCNT_OFF));
        }

        // A too small buffer gets whole entries only.
        copied = Q9M_ModDirCopyOut((Q9_u32)(unsigned long)buf,
                                   Q9M_MODDIR_ENTRY_BYTES + Q9M_MODDIR_ENTRY_BYTES / 2);
        checkU32("Q$GModDr cuts to whole entries",
                 copied, entries >= 1 ? Q9M_MODDIR_ENTRY_BYTES : 0);

        copied = Q9M_ModDirCopyOut((Q9_u32)(unsigned long)buf, 0);
        checkU32("Q$GModDr with buffer size 0 copies nothing", copied, 0);

        copied = Q9M_ModDirCopyOut(0, sizeof(buf));
        checkU32("Q$GModDr with a null buffer copies nothing", copied, 0);
    }

    // Q$DatMod (callcode $25): creates a data module in memory and enters it into the directory.
    // The created module must pass every check this kernel makes on a module (sync, size,
    // header parity, CRC) and be found by Q$Link.
    {
        static const char dmName[] = "shareddata";
        Q9_u32 hdr = 0, data = 0, past = 0;
        Q9_u16 err = 0xFFFF;
        Q9_u32 total;
        Q9_u32 parity;
        Q9_u32 k;

        printf("\n--- Q$DatMod ---\n");
        g_datmodNext = 0;
        g_freeMemCalls = 0;

        checkU32("Q$DatMod creates a data module",
                 Q9M_ModCreateData(64, 0x0001, 0x0555, (Q9_u16)(Q9M_MT_DATA << 8),
                                   (Q9_u32)(unsigned long)dmName,
                                   &hdr, &data, &past, &err), 1);
        checkU32("Q$DatMod reports no error", (Q9_u32)err, 0);
        checkU32("the data pointer is behind the 48-byte header",
                 data - hdr, Q9M_MH_HEADER_SIZE);
        checkU32("(A0) points behind the name",
                 past, (Q9_u32)(unsigned long)dmName + 10UL);

        total = Q9M_ReadU32BE((const Q9_u8 *)hdr + Q9M_MH_SIZE);
        checkU32("the module size is rounded up to 16 bytes", total % 16UL, 0);
        checkU32("and holds header, data, name and CRC",
                 (Q9_u32)(total >= Q9M_MH_HEADER_SIZE + 64UL + 10UL + 3UL), 1);

        checkU32("the sync word is at the start",
                 (Q9_u32)((Q9M_GetU8Raw(hdr) << 8) | Q9M_GetU8Raw(hdr + 1)), 0x4AFCUL);

        parity = 0;
        for (k = 0; k < Q9M_MH_PARITY + 2UL; k += 2)
            parity ^= ((Q9_u32)Q9M_GetU8Raw(hdr + k) << 8) | (Q9_u32)Q9M_GetU8Raw(hdr + k + 1);
        checkU32("the header parity is right", parity, 0xFFFFUL);

        checkU32("the CRC of the created module is right",
                 Q9M_CrcAccumulate(0xFFFFFFFFUL, hdr, total), 0x00800FE3UL);

        // The data area must be cleared.
        {
            Q9_u32 nonzero = 0;
            for (k = 0; k < 64UL; ++k)
                if (Q9M_GetU8Raw(data + k) != 0)
                    nonzero++;
            checkU32("the data area is cleared", nonzero, 0);
        }

        // And the module can be found in the directory.
        checkU32("Q$Link finds the created data module",
                 (Q9_u32)(Q9M_ModDirLinkByName(0, "shareddata") == hdr), 1);

        err = 0;
        checkU32("Q$DatMod refuses a null pointer as name",
                 Q9M_ModCreateData(16, 0, 0, 0x0400, 0, &hdr, &data, &past, &err), 0);
        checkU32("Q$DatMod reports $CE for it", (Q9_u32)err, 0x00CEUL);

        err = 0;
        checkU32("Q$DatMod refuses an empty name",
                 Q9M_ModCreateData(16, 0, 0, 0x0400,
                                   (Q9_u32)(unsigned long)"", &hdr, &data, &past, &err), 0);

        err = 0;
        checkU32("Q$DatMod reports exhausted memory cleanly",
                 Q9M_ModCreateData(100000UL, 0, 0, 0x0400,
                                   (Q9_u32)(unsigned long)dmName,
                                   &hdr, &data, &past, &err), 0);
        checkU32("and uses $CF (memory full) for it", (Q9_u32)err, 0x00CFUL);
    }

    checkU32("directory bookkeeping preserves all sealed module bytes",
             memcmp(sealed, region, sizeof(region)) == 0, 1);
    for (i = 0; i < sizeof(region); i += 64)
        checkU32("resident fixture CRC remains valid",
                 Q9M_CrcAccumulate(0xFFFFFFFFUL, (Q9_u32)(unsigned long)(region + i), 64),
                 0x00800FE3UL);

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
