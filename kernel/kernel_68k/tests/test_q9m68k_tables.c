//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_tables.c
//
// Description:  Host test of q9m68k_tables.c. The globals and pool cells are redirected to a test
//               buffer before the include; Q9M_AllocMem is a simple bump allocator (the arena has
//               its own test), so only the slicing and free list logic of q9m68k_tables.c is
//               checked.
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
// 26-11-28| 0.11| Descriptor size from the init stack size ($7E), D_ProcSz                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <string.h>

static unsigned char g_fakeGlobals[0x2000];  // covers SYSDIS/USRDIS/MODDIR and the pool cells
static unsigned char g_fakePool[1 << 20];  // 1 MB "arena" for the fake allocator
static unsigned long g_fakePoolNext;

// The test cells are 16 bytes apart, not at the real offsets: Q9_u32 has 8 bytes on this host
// and a store would overwrite neighbour fields.
#define Q9_D_SYSDIS             ((unsigned long)(g_fakeGlobals + 0x000))
#define Q9_D_USRDIS             ((unsigned long)(g_fakeGlobals + 0x010))
#define Q9_D_MODDIR             ((unsigned long)(g_fakeGlobals + 0x020))
#define Q9_D_MODDIR_END         ((unsigned long)(g_fakeGlobals + 0x030))
#define Q9M_PROCPOOL_BASE_ADDR  ((unsigned long)(g_fakeGlobals + 0x040))
#define Q9M_PROCPOOL_FREE_ADDR  ((unsigned long)(g_fakeGlobals + 0x050))
#define Q9M_PATHPOOL_BASE_ADDR  ((unsigned long)(g_fakeGlobals + 0x060))
#define Q9M_PATHPOOL_FREE_ADDR  ((unsigned long)(g_fakeGlobals + 0x070))
#define Q9M_PROCPOOL_COUNT_ADDR ((unsigned long)(g_fakeGlobals + 0x080))
// The directory list cells must be redirected too (the real addresses $1234/$1238 cannot be
// written on the host).
#define Q9M_MODDIR_FREE_ADDR    ((unsigned long)(g_fakeGlobals + 0x090))
#define Q9M_MODDIR_HEAD_ADDR    ((unsigned long)(g_fakeGlobals + 0x0A0))
#define Q9_D_PROCSZ_ADDR        ((unsigned long)(g_fakeGlobals + 0x0B0))

// Fake allocator: bump allocator, nothing is freed in this test.
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_AllocMem
// Description:  Fake allocator: hands out consecutive pieces of the test pool.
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

#include "q9m68k_tables.c"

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

//-------------------------------------------------------------------------------------------------
// Function:     buildFakeInit
// Description:  Builds a minimal init module with the three fields Q9M_SetupTables reads.
// Parameter:    unsigned char *buf
//               unsigned short procs
//               unsigned short paths
//               unsigned short mdirSz
// Return:       void
//-------------------------------------------------------------------------------------------------
static void buildFakeInit(unsigned char *buf, unsigned short procs, unsigned short paths, unsigned short mdirSz)
{
    memset(buf, 0, 0x80);
    buf[Q9M_INIT_OFF_SYSSTK]     = 0x10;          // system stack $1000
    buf[Q9M_INIT_OFF_SYSSTK + 1] = 0x00;
    buf[Q9M_INIT_OFF_PROCS]     = (unsigned char)(procs >> 8);
    buf[Q9M_INIT_OFF_PROCS + 1] = (unsigned char)(procs & 0xFF);
    buf[Q9M_INIT_OFF_PATHS]     = (unsigned char)(paths >> 8);
    buf[Q9M_INIT_OFF_PATHS + 1] = (unsigned char)(paths & 0xFF);
    buf[Q9M_INIT_OFF_MDIRSZ]     = (unsigned char)(mdirSz >> 8);
    buf[Q9M_INIT_OFF_MDIRSZ + 1] = (unsigned char)(mdirSz & 0xFF);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    static unsigned char fakeInit[0x80];

    memset(g_fakeGlobals, 0xCC, sizeof(g_fakeGlobals));
    // Fill the pool with garbage so a missing clear loop in Q9M_SetupTables fails for real.
    memset(g_fakePool, 0xCC, sizeof(g_fakePool));
    buildFakeInit(fakeInit, /*procs=*/4, /*paths=*/2, /*mdirSz=*/3);

    checkU32("Q9M_SetupTables() result (0 = success)", Q9M_SetupTables(fakeInit, 0x80), 0);
    // $400 + stack $1000 + reserve $600 = $1A00
    checkU32("D_ProcSz = $400 + init stack + C kernel reserve",
             *(unsigned short *)Q9_D_PROCSZ_ADDR, 0x1A00);

    // SYSDIS and USRDIS are $800 bytes apart.
    {
        Q9_u32 sysdis = *(Q9_u32 *)Q9_D_SYSDIS;
        Q9_u32 usrdis = *(Q9_u32 *)Q9_D_USRDIS;
        checkU32("USRDIS is exactly 0x800 bytes after SYSDIS", usrdis - sysdis, Q9M_SYSDIS_SIZE);
    }

    // Module directory start/end fit mdirSz=3 (3*16 = 48 bytes).
    {
        Q9_u32 moddirStart = *(Q9_u32 *)Q9_D_MODDIR;
        Q9_u32 moddirEnd   = *(Q9_u32 *)Q9_D_MODDIR_END;
        checkU32("module directory size == mdirSz*16", moddirEnd - moddirStart, 3 * Q9M_MODDIR_ENTRY_SIZE);
    }

    // Process pool with 4 slots: the free list has 4 chained entries, then the end.
    {
        Q9_u32 base = *(Q9_u32 *)Q9M_PROCPOOL_BASE_ADDR;
        Q9_u32 cur = *(Q9_u32 *)Q9M_PROCPOOL_FREE_ADDR;
        int count = 0;
        checkU32("process free list starts at the pool start", cur, base);
        checkU32("process slots are D_ProcSz apart", *(Q9_u32 *)cur - base, 0x1A00);
        while (cur != 0 && count < 10) {
            cur = *(Q9_u32 *)cur;
            count++;
        }
        checkU32("process free list has exactly 4 entries", (Q9_u32)count, 4);
    }

    // The process count is stored globally (the pool scan of Q$Wait needs its bound).
    checkU32("Q9M_PROCPOOL_COUNT_ADDR == procs (4)", *(Q9_u32 *)Q9M_PROCPOOL_COUNT_ADDR, 4);

    // The clear loop must clear the whole pool before the free list links are set. Offset
    // 0x08 is checked: on this host the 8-byte link store at offset 0 also hits 0x04.
    {
        Q9_u32 base = *(Q9_u32 *)Q9M_PROCPOOL_BASE_ADDR;
        checkU32("process pool slot 0 offset 0x08 == 0 (whole slot cleared)",
                 *(Q9_u32 *)(base + 0x08), 0);
        checkU32("process pool slot 3 offset 0x08 == 0 (whole slot cleared)",
                 *(Q9_u32 *)(base + 3 * 0x1A00 + 0x08), 0);
    }

    // Path pool with 2 slots.
    {
        Q9_u32 cur = *(Q9_u32 *)Q9M_PATHPOOL_FREE_ADDR;
        int count = 0;
        while (cur != 0 && count < 10) {
            cur = *(Q9_u32 *)cur;
            count++;
        }
        checkU32("path free list has exactly 2 entries", (Q9_u32)count, 2);
    }

    // An allocation failure (pool too small) is reported, not ignored.
    {
        unsigned char tinyInit[0x80];
        unsigned long savedNext = g_fakePoolNext;
        g_fakePoolNext = sizeof(g_fakePool) - 4;  // almost used up
        buildFakeInit(tinyInit, 1000, 1000, 1000);  // surely too large for the rest
        checkU32("failure on arena exhaustion is reported (1)", Q9M_SetupTables(tinyInit, 0x80), 1);
        g_fakePoolNext = savedNext;
    }

    // Size rules of the reference kernel: a stack size below the minimum ($5DC) is ignored
    // (result 2, the caller warns), an init module too short for $7E takes the minimum
    // silently; the size is rounded up to 16 bytes.
    {
        unsigned char init2[0x80];
        Q9_u32 ignored;

        buildFakeInit(init2, 1, 1, 1);
        init2[Q9M_INIT_OFF_SYSSTK] = 0x01;            // $100: too small
        init2[Q9M_INIT_OFF_SYSSTK + 1] = 0x00;
        checkU32("stack below minimum: size from the minimum ($FE0)",
                 Q9M_ProcDescSizeFromInit(init2, 0x80, &ignored), 0xFE0);
        checkU32("stack below minimum: reported as ignored", ignored, 1);
        checkU32("stack below minimum: Q9M_SetupTables result 2", Q9M_SetupTables(init2, 0x80), 2);
        checkU32("stack below minimum: D_ProcSz $FE0", *(unsigned short *)Q9_D_PROCSZ_ADDR, 0xFE0);
        checkU32("init module without $7E: minimum ($FE0)",
                 Q9M_ProcDescSizeFromInit(init2, 0x7C, &ignored), 0xFE0);
        checkU32("init module without $7E: not reported", ignored, 0);
        init2[Q9M_INIT_OFF_SYSSTK] = 0x05;            // $5E1: rounded up
        init2[Q9M_INIT_OFF_SYSSTK + 1] = 0xE1;
        checkU32("size rounded up to 16 ($400 + $5E1 + $600 -> $FF0)",
                 Q9M_ProcDescSizeFromInit(init2, 0x80, &ignored), 0xFF0);
        init2[Q9M_INIT_OFF_SYSSTK] = 0xFF;            // $FF00: limited to a word
        init2[Q9M_INIT_OFF_SYSSTK + 1] = 0x00;
        checkU32("size limited to $FFF0 (D_ProcSz is a word)",
                 Q9M_ProcDescSizeFromInit(init2, 0x80, &ignored), 0xFFF0);
    }

    printf("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
