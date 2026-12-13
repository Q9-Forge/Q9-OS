//-------------------------------------------------------------------------------------------------
// File:         q9m68k_moddir.c
//
// Description:  Module directory and the module services: Q$Link, Q$UnLink, Q$FModul, Q$VModul,
//               Q$UnLoad, Q$CRC, Q$SetCRC, Q$GModDr, Q$DatMod. Q$Link searches the in-memory
//               directory only; loading from disk is Q$Load.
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
// 26-12-13| 0.11| Q$GModDr returns OS-9 records (md_mptr first), not the kernel's entries   | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Directory entry (16 bytes, the kernel's own layout; no module reads it):
//   +$00  next      (4)  free list or directory list, 0 = end
//   +$04  header    (4)  module header
//   +$08  ty/lang   (2)  type (high) / language (low), copied from the module
//   +$0A  attr/rev  (2)  attributes (high) / revision (low), copied
//   +$0C  links     (2)  link count
//   +$0E  flags     (2)  bit 0 = permanent (never removed)
// Two lists over the same slot pool (prepared by q9m68k_tables.c): the free list and the active
// directory list; a slot is always in exactly one of them.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

extern int Q9M_CheckSyncWord(const Q9_u8 *addr, Q9_u32 availableLen);       // q9m68k_modcheck.c
extern int Q9M_ValidModuleHeader(const Q9_u8 *addr, Q9_u32 availableLen);   // q9m68k_modcheck.c
extern Q9_u32 Q9M_AllocMem(Q9_u32 requestedSize);   // q9m68k_arena.c
extern void   Q9M_FreeMem(Q9_u32 addr, Q9_u32 size); // q9m68k_arena.c
#if Q9M_MEMTRACE_COMPILETIME
extern void Q9M_MemTraceSetModule(Q9_u32 header);
extern void Q9M_MemTraceClearModule(void);
extern void Q9M_MemTraceEmit(Q9_u32 operation, Q9_u32 requested,
                             Q9_u32 address, Q9_u32 size, Q9_u32 error,
                             Q9_u32 freeHead);
#define Q9M_MEMTRACE_OP_MODULE_LOAD 7UL
#endif

// Module header offsets.
#define Q9M_MH_SIZE     0x04UL
#define Q9M_MH_NAME     0x0CUL
#define Q9M_MH_TYLANG   0x12UL   // type and language as one word

#ifndef Q9_D_MODDIR
#define Q9_D_MODDIR 0x03CUL
#endif
#ifndef Q9_D_MODDIR_END
#define Q9_D_MODDIR_END (Q9_D_MODDIR + 4)
#endif

// Entry field offsets; a 64-bit test host overrides them (its 8-byte Q9_u32 writes would
// overlap neighbouring fields).
#ifndef Q9M_MODDIR_NEXT_OFF
#define Q9M_MODDIR_NEXT_OFF    0x00UL
#endif
#ifndef Q9M_MODDIR_HDRPTR_OFF
#define Q9M_MODDIR_HDRPTR_OFF  0x04UL
#endif
#ifndef Q9M_MODDIR_TYLANG_OFF
#define Q9M_MODDIR_TYLANG_OFF  0x08UL
#endif
#ifndef Q9M_MODDIR_ATTREV_OFF
#define Q9M_MODDIR_ATTREV_OFF  0x0AUL
#endif
#ifndef Q9M_MODDIR_LINKCNT_OFF
#define Q9M_MODDIR_LINKCNT_OFF 0x0CUL
#endif
#ifndef Q9M_MODDIR_FLAGS_OFF
#define Q9M_MODDIR_FLAGS_OFF   0x0EUL
#endif
#ifndef Q9M_MODDIR_FLAG_PERM
#define Q9M_MODDIR_FLAG_PERM   0x0001U
#endif

// Kernel cells after Q9M_TrapHandlerScratch ($1230, q9m68k_entry.a).
#ifndef Q9M_MODDIR_FREE_ADDR
#define Q9M_MODDIR_FREE_ADDR 0x1234UL
#endif
#ifndef Q9M_MODDIR_HEAD_ADDR
#define Q9M_MODDIR_HEAD_ADDR 0x1238UL
#endif

// Return buffer of Q$VModul (20 bytes, reused; see Q9M_ModDirValidateAndAdd), after
// Q9M_SRqCMemFrameScratch ($1640, q9m68k_entry.a).
#ifndef Q9M_VMODUL_RETBUF
#define Q9M_VMODUL_RETBUF 0x1650UL
#endif

#define Q9M_E_MNF    0x00DDU // module not found
#define Q9M_E_BMID   0x00CDU // bad module id
#define Q9M_E_BMHP   0x00ECU // bad module header parity
#define Q9M_E_BMCRC  0x00E8U // bad module CRC
#define Q9M_E_MEMFUL 0x00CFU // memory full

// Q$FModul scratch block ($2418..$2433; the alarm table occupies $1A00..).
#define Q9M_FMODUL_SCRATCH_TYLANG 0x2418UL
#define Q9M_FMODUL_SCRATCH_NAME   0x241CUL
#define Q9M_FMODUL_SCRATCH_OUTTY  0x2420UL
#define Q9M_FMODUL_SCRATCH_OUTAR  0x2424UL
#define Q9M_FMODUL_SCRATCH_ENTRY  0x2428UL
#define Q9M_FMODUL_SCRATCH_ERROR  0x242CUL
#define Q9M_FMODUL_SCRATCH_OK     0x2430UL

// Search diagnosis in the debug extension area: makes a broken (cyclic) directory list
// visible instead of letting the kernel loop forever.
#ifndef Q9M_FLINK_DIAG_ITER
#define Q9M_FLINK_DIAG_ITER       0x154180UL
#define Q9M_FLINK_DIAG_SLOT       0x154184UL
#define Q9M_FLINK_DIAG_HEADER     0x154188UL
#define Q9M_FLINK_DIAG_GUARD      0x15418CUL
#endif
#define Q9M_FLINK_DIAG_MAX        256UL

// Q$DatMod scratch cells (after the Q$Trans block $19A8..$19B0, q9m68k_sysmem.c).
#ifndef Q9M_DATMOD_SCRATCH_SIZE
#define Q9M_DATMOD_SCRATCH_SIZE    0x19B8UL // Q9_u32: D0.l in / type+language out
#define Q9M_DATMOD_SCRATCH_ATTREV  0x19BCUL // Q9_u32: D1.w in/out
#define Q9M_DATMOD_SCRATCH_ACCESS  0x19C0UL // Q9_u32: D2.w in
#define Q9M_DATMOD_SCRATCH_TYLANG  0x19C4UL // Q9_u32: D3.w in
#define Q9M_DATMOD_SCRATCH_NAME    0x19C8UL // Q9_u32: A0 in/out
#define Q9M_DATMOD_SCRATCH_DATA    0x19CCUL // Q9_u32: A1 out
#define Q9M_DATMOD_SCRATCH_HDR     0x19D0UL // Q9_u32: A2 out
#define Q9M_DATMOD_SCRATCH_ERROR   0x19D4UL // Q9_u32: D1.w out on error
#define Q9M_DATMOD_SCRATCH_SUCCESS 0x19D8UL // Q9_u32: 0/1
#endif

#define Q9M_MT_DATA   0x04U   // module type: data
#define Q9M_E_BNAM    0x00CEU // bad name

// Q$UnLoad and Q$CRC scratch cells (after the Q$CpyMem block $18D0..$18E4, q9m68k_procapi.c).
// All cells are 32 bits wide; the assembler reads word values as the low word ("+2").
#ifndef Q9M_UNLOAD_SCRATCH_TYLANG
#define Q9M_UNLOAD_SCRATCH_TYLANG  0x18E8UL // Q9_u32: D0.w in
#define Q9M_UNLOAD_SCRATCH_NAME    0x18ECUL // Q9_u32: A0 in
#define Q9M_UNLOAD_SCRATCH_ERROR   0x18F0UL // Q9_u32: D1.w out on error
#define Q9M_UNLOAD_SCRATCH_SUCCESS 0x18F4UL // Q9_u32: 0/1
#endif
#ifndef Q9M_CRC_SCRATCH_COUNT
#define Q9M_CRC_SCRATCH_COUNT      0x18F8UL // Q9_u32: D0.l in
#define Q9M_CRC_SCRATCH_ACCUM      0x18FCUL // Q9_u32: D1.l in/out
#define Q9M_CRC_SCRATCH_ADDR       0x1900UL // Q9_u32: A0 in
#endif
#ifndef Q9M_SETCRC_SCRATCH_ADDR
#define Q9M_SETCRC_SCRATCH_ADDR    0x1904UL // Q9_u32: A0 in
#define Q9M_SETCRC_SCRATCH_ERROR   0x1908UL // Q9_u32: D1.w out on error
#define Q9M_SETCRC_SCRATCH_SUCCESS 0x190CUL // Q9_u32: 0/1
#endif
#ifndef Q9M_GMODDR_SCRATCH_BUF
#define Q9M_GMODDR_SCRATCH_BUF     0x1910UL // Q9_u32: A0 in
#define Q9M_GMODDR_SCRATCH_COUNT   0x1914UL // Q9_u32: D1.l in/out
#endif

// Size of one entry when copied out (Q$GModDr): 16 bytes; a host test with wider fields overrides
// it.
#ifndef Q9M_MODDIR_ENTRY_BYTES
#define Q9M_MODDIR_ENTRY_BYTES     16UL
#endif

// Fields of one Q$GModDr record (OS-9 struct mod_dir, as module.h of the tools declares it):
// md_mptr, md_group, md_static (Q9_u32 each), md_link, md_mchk (Q9_u16 each). A host test with
// wider fields overrides the offsets.
#ifndef Q9M_GMODDR_MPTR_OFF
#define Q9M_GMODDR_MPTR_OFF        0x00UL   // module header
#define Q9M_GMODDR_GROUP_OFF       0x04UL   // module group: the module itself (no groups here)
#define Q9M_GMODDR_STATIC_OFF      0x08UL   // group static storage: none
#define Q9M_GMODDR_LINK_OFF        0x0CUL   // link count
#define Q9M_GMODDR_MCHK_OFF        0x0EUL   // header check: not kept, 0
#endif

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_GetU16BE / Q9M_ReadU32BE
// Description:  Read big-endian values from module data byte by byte (host independent, safe at
//               odd addresses).
// Parameter:    address of the value
// Return:       value
//-------------------------------------------------------------------------------------------------
static Q9_u16 Q9M_GetU16BE(Q9_u32 addr)
{
    const Q9_u8 *p = (const Q9_u8 *)addr;
    return (Q9_u16)((p[0] << 8) | p[1]);
}

static Q9_u32 Q9M_ReadU32BE(const Q9_u8 *p)
{
    return ((Q9_u32)p[0] << 24) | ((Q9_u32)p[1] << 16) |
           ((Q9_u32)p[2] << 8) | (Q9_u32)p[3];
}

static void Q9M_SetU8(Q9_u32 addr, Q9_u8 value) { *(volatile Q9_u8 *)addr = value; }
static Q9_u8 Q9M_GetU8Raw(Q9_u32 addr) { return *(volatile Q9_u8 *)addr; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirSetU16
// Description:  Writes a word to an absolute address (field of a module directory entry).
// Parameter:    Q9_u32 addr                      address
//               Q9_u16 value                     value
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ModDirSetU16(Q9_u32 addr, Q9_u16 value)
{
    *(volatile Q9_u16 *)addr = value;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirGetU16
// Description:  Reads a word from an absolute address (field of a module directory entry).
// Parameter:    Q9_u32 addr                      address
// Return:       Q9_u16                           value
//-------------------------------------------------------------------------------------------------
static Q9_u16 Q9M_ModDirGetU16(Q9_u32 addr)
{
    return *(volatile Q9_u16 *)addr;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirIsNameChar
// Description:  Character inside a module name: letters, digits, '_', '.', '$' (as Q$PrsNam).
// Parameter:    Q9_u8 c                          character
// Return:       int                              1 if a name character
//-------------------------------------------------------------------------------------------------
static int Q9M_ModDirIsNameChar(Q9_u8 c)
{
    return (c >= '0' && c <= '9') ||
           (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') ||
           c == '_' || c == '.' || c == '$';
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirNamesMatch
// Description:  Case-insensitive compare of a module name with a searched name. The searched name
//               ends at its first non-name character, so text may follow: opening "/dd/startup"
//               links the module "dd" with the rest of the path behind it. A module name ends
//               with a zero byte or with bit 7 set on its last character.
// Parameter:    const Q9_u8 *moduleName          name inside the module
//               Q9_u32 nameMaxLen                readable bytes of the module name
//               const char *targetName           searched name
// Return:       int                              1 if they match
//-------------------------------------------------------------------------------------------------
static int Q9M_ModDirNamesMatch(const Q9_u8 *moduleName, Q9_u32 nameMaxLen, const char *targetName)
{
    Q9_u32 i;

    for (i = 0; i < nameMaxLen; i++) {
        Q9_u8 a = moduleName[i];
        Q9_u8 b = (Q9_u8)targetName[i];
        Q9_u8 aEnd = (Q9_u8)(a & 0x80U);
        Q9_u8 aLower;
        Q9_u8 bLower;

        if (a == 0)
            return Q9M_ModDirIsNameChar(b) ? 0 : 1;

        a = (Q9_u8)(a & 0x7fU);
        b = (Q9_u8)(b & 0x7fU);
        aLower = (a >= 'A' && a <= 'Z') ? (Q9_u8)(a + ('a' - 'A')) : a;
        bLower = (b >= 'A' && b <= 'Z') ? (Q9_u8)(b + ('a' - 'A')) : b;

        if (aLower != bLower)
            return 0;

        if (aEnd) {
            b = (Q9_u8)targetName[i + 1U];
            return b == 0 || !Q9M_ModDirIsNameChar((Q9_u8)(b & 0x7fU));
        }
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirPoolAlloc / Q9M_ModDirPoolFree / Q9M_ModDirListPush
// Description:  Take a slot from the free list (0 = pool used up) / give it back / push it to the
//               front of the directory list (the order has no meaning).
// Parameter:    Q9_u32 slot                      slot (free, push)
// Return:       Q9_u32 slot (alloc) / void
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_ModDirPoolAlloc(void)
{
    Q9_u32 head = Q9M_GetU32(Q9M_MODDIR_FREE_ADDR);

    if (head == 0)
        return 0;

    Q9M_SetU32(Q9M_MODDIR_FREE_ADDR, Q9M_GetU32(head + Q9M_MODDIR_NEXT_OFF));
    return head;
}

static void Q9M_ModDirPoolFree(Q9_u32 slot)
{
    Q9M_SetU32(slot + Q9M_MODDIR_NEXT_OFF, Q9M_GetU32(Q9M_MODDIR_FREE_ADDR));
    Q9M_SetU32(Q9M_MODDIR_FREE_ADDR, slot);
}

static void Q9M_ModDirListPush(Q9_u32 slot)
{
    Q9M_SetU32(slot + Q9M_MODDIR_NEXT_OFF, Q9M_GetU32(Q9M_MODDIR_HEAD_ADDR));
    Q9M_SetU32(Q9M_MODDIR_HEAD_ADDR, slot);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirAdd
// Description:  Enters an already validated module into the directory.
// Parameter:    const Q9_u8 *hdr                 module header
// Return:       Q9_u32                           slot, 0 if the pool is used up
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_ModDirAdd(const Q9_u8 *hdr)
{
    Q9_u32 hdrAddr = (Q9_u32)(unsigned long)hdr;
    Q9_u32 slot = Q9M_ModDirPoolAlloc();

    if (slot == 0)
        return 0;

    Q9M_SetU32(slot + Q9M_MODDIR_HDRPTR_OFF, hdrAddr);
    Q9M_ModDirSetU16(slot + Q9M_MODDIR_TYLANG_OFF, Q9M_GetU16BE(hdrAddr + Q9M_MH_TYLANG));
    Q9M_ModDirSetU16(slot + Q9M_MODDIR_ATTREV_OFF, Q9M_GetU16BE(hdrAddr + Q9M_MH_TYLANG + 2));
    Q9M_ModDirSetU16(slot + Q9M_MODDIR_LINKCNT_OFF, 0);
    Q9M_ModDirSetU16(slot + Q9M_MODDIR_FLAGS_OFF, 0);

    Q9M_ModDirListPush(slot);
    return slot;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirMarkPermanent
// Description:  Marks an entry permanent (never removed from the directory).
// Parameter:    Q9_u32 slot                      slot
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_ModDirMarkPermanent(Q9_u32 slot)
{
    Q9M_ModDirSetU16(slot + Q9M_MODDIR_FLAGS_OFF,
                     (Q9_u16)(Q9M_ModDirGetU16(slot + Q9M_MODDIR_FLAGS_OFF) |
                              Q9M_MODDIR_FLAG_PERM));
}

#ifndef Q9_D_TOTRAM
#define Q9_D_TOTRAM 0x06CUL
#endif
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirPopulateFromBootList
// Description:  Scans the boot list once at boot and enters every valid module (no name filter,
//               no revision choice: Q$Link picks the highest revision when searching). Boot
//               modules stay in memory, so their entries are permanent. Regions outside the
//               installed RAM are skipped: the boot list also names the remapped boot ROM, and
//               512 KB of ROM data produce false module matches sooner or later.
// Parameter:    const Q9_u8 *bootList            pairs {base, length}, ended by base 0
// Return:       Q9_u32                           number of modules entered
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ModDirPopulateFromBootList(const Q9_u8 *bootList)
{
    Q9_u32 added = 0;
    Q9_u32 regionIndex;
    Q9_u32 totalRam;

    if (bootList == 0)
        return 0;

    totalRam = Q9M_GetU32(Q9_D_TOTRAM);

    for (regionIndex = 0; regionIndex < 64; regionIndex++) {
        const Q9_u8 *entry = bootList + (regionIndex * 8);
        Q9_u32 regionBase = Q9M_ReadU32BE(entry);
        Q9_u32 regionLen  = Q9M_ReadU32BE(entry + 4);
        Q9_u32 offset = 0;

        if (regionBase == 0)
            break;

        if (totalRam != 0 && regionBase >= totalRam)
            continue;               // outside the installed RAM (e.g. ROM remap)

        while (offset + 0x30UL <= regionLen) {
            const Q9_u8 *candidate = (const Q9_u8 *)(regionBase + offset);
            Q9_u32 remaining = regionLen - offset;
            Q9_u32 moduleSize;

            if (!Q9M_CheckSyncWord(candidate, remaining)) {
                offset += 2;
                continue;
            }
            if (!Q9M_ValidModuleHeader(candidate, remaining)) {
                offset += 2;
                continue;
            }

            moduleSize = Q9M_ReadU32BE(candidate + Q9M_MH_SIZE);
            if (moduleSize == 0) {
                offset += 2;
                continue;
            }

            offset += moduleSize;

            {
                Q9_u32 newSlot = Q9M_ModDirAdd(candidate);
                if (newSlot != 0) {
                    Q9M_ModDirMarkPermanent(newSlot);
                    added++;
                }
            }
        }
    }

    return added;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirFindSlotByName
// Description:  Searches the directory by type/language filter and name, without side effects.
//               Type (high byte) and language (low byte) are compared separately, each with
//               "0 = any": drivers and file managers carry language 1 while the callers ask with
//               language 0 (e.g. $0E00 for a driver), so a word compare would fail.
// Parameter:    Q9_u16 desiredTyLang             filter
//               const char *name                 name
//               int highestRevision              1 = best match (highest revision, Q$Link,
//                                                Q$UnLoad); 0 = first match (Q$FModul)
// Return:       Q9_u32                           slot, 0 if not found
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_ModDirFindSlotByName(Q9_u16 desiredTyLang, const char *name,
                                       int highestRevision)
{
    Q9_u32 slot = Q9M_GetU32(Q9M_MODDIR_HEAD_ADDR);
    Q9_u32 bestSlot = 0;
    Q9_u32 bestRevision = 0;
    Q9_u32 iterations = 0;
    Q9_u32 hdrAddr;
    Q9_u16 tyLang;
    Q9_u16 wantType;
    Q9_u16 wantLang;
    Q9_u16 haveType;
    Q9_u16 haveLang;
    Q9_u32 nameOffset;
    Q9_u32 moduleSize;
    Q9_u32 revision;

    Q9M_SetU32(Q9M_FLINK_DIAG_ITER, 0);
    Q9M_SetU32(Q9M_FLINK_DIAG_SLOT, 0);
    Q9M_SetU32(Q9M_FLINK_DIAG_HEADER, 0);
    Q9M_SetU32(Q9M_FLINK_DIAG_GUARD, 0);

    while (slot != 0) {
        if (iterations++ >= Q9M_FLINK_DIAG_MAX) {
            // A valid directory is much smaller; the guard shows the list did not end.
            Q9M_SetU32(Q9M_FLINK_DIAG_ITER, iterations);
            Q9M_SetU32(Q9M_FLINK_DIAG_GUARD, 1);
            return 0;
        }
        hdrAddr = Q9M_GetU32(slot + Q9M_MODDIR_HDRPTR_OFF);
        tyLang  = Q9M_ModDirGetU16(slot + Q9M_MODDIR_TYLANG_OFF);

        Q9M_SetU32(Q9M_FLINK_DIAG_ITER, iterations);
        Q9M_SetU32(Q9M_FLINK_DIAG_SLOT, slot);
        Q9M_SetU32(Q9M_FLINK_DIAG_HEADER, hdrAddr);

        wantType = (Q9_u16)((desiredTyLang >> 8) & 0x00FFU);
        wantLang = (Q9_u16)(desiredTyLang & 0x00FFU);
        haveType = (Q9_u16)((tyLang >> 8) & 0x00FFU);
        haveLang = (Q9_u16)(tyLang & 0x00FFU);

        if ((wantType == 0 || wantType == haveType) &&
            (wantLang == 0 || wantLang == haveLang)) {
            nameOffset = Q9M_ReadU32BE((const Q9_u8 *)hdrAddr + Q9M_MH_NAME);
            moduleSize = Q9M_ReadU32BE((const Q9_u8 *)hdrAddr + Q9M_MH_SIZE);

            if (nameOffset < moduleSize &&
                Q9M_ModDirNamesMatch((const Q9_u8 *)(hdrAddr + nameOffset), moduleSize - nameOffset, name)) {
                revision = ((const Q9_u8 *)hdrAddr)[0x15];

                if (!highestRevision)
                    return slot;
                if (bestSlot == 0 || revision > bestRevision) {
                    bestSlot = slot;
                    bestRevision = revision;
                }
            }
        }

        slot = Q9M_GetU32(slot + Q9M_MODDIR_NEXT_OFF);
    }

    Q9M_SetU32(Q9M_FLINK_DIAG_ITER, iterations);
    return bestSlot;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirLinkByName
// Description:  Q$Link inside the kernel: best match, link count + 1.
// Parameter:    Q9_u16 desiredTyLang             filter
//               const char *name                 name
// Return:       Q9_u32                           module header, 0 if not found
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ModDirLinkByName(Q9_u16 desiredTyLang, const char *name)
{
    Q9_u32 bestSlot = Q9M_ModDirFindSlotByName(desiredTyLang, name, 1);

    if (bestSlot == 0)
        return 0;

    Q9M_ModDirSetU16(bestSlot + Q9M_MODDIR_LINKCNT_OFF,
                      (Q9_u16)(Q9M_ModDirGetU16(bestSlot + Q9M_MODDIR_LINKCNT_OFF) + 1));

    return Q9M_GetU32(bestSlot + Q9M_MODDIR_HDRPTR_OFF);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysFModulImpl
// Description:  Q$FModul: lookup without changing the link count (first match). Also writes
//               the call into debug cells $15415C..$15416F for the emulator.
// Parameter:    none (scratch cells)
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysFModulImpl(void)
{
    Q9_u16 desired = (Q9_u16)Q9M_GetU32(Q9M_FMODUL_SCRATCH_TYLANG);
    Q9_u32 nameAddr = Q9M_GetU32(Q9M_FMODUL_SCRATCH_NAME);
    const char *name = (const char *)(unsigned long)nameAddr;
    Q9_u32 slot = Q9M_ModDirFindSlotByName(desired, name, 0);

    Q9M_SetU32(0x15415CUL, (Q9_u32)desired);
    Q9M_SetU32(0x154160UL, nameAddr);
    Q9M_SetU32(0x154164UL, slot);

    Q9M_SetU32(Q9M_FMODUL_SCRATCH_OK, 0);
    if (slot == 0) {
        Q9M_SetU32(Q9M_FMODUL_SCRATCH_ERROR, Q9M_E_MNF);
        Q9M_SetU32(0x154168UL, Q9M_E_MNF);
        Q9M_SetU32(0x15416CUL, 0);
        return;
    }

    Q9M_SetU32(Q9M_FMODUL_SCRATCH_OUTTY,
               (Q9_u32)Q9M_ModDirGetU16(slot + Q9M_MODDIR_TYLANG_OFF));
    Q9M_SetU32(Q9M_FMODUL_SCRATCH_OUTAR,
               (Q9_u32)Q9M_ModDirGetU16(slot + Q9M_MODDIR_ATTREV_OFF));
    Q9M_SetU32(Q9M_FMODUL_SCRATCH_ENTRY, slot);
    Q9M_SetU32(Q9M_FMODUL_SCRATCH_OK, 1);
    Q9M_SetU32(0x154168UL, 0);
    Q9M_SetU32(0x15416CUL, 1);
}

// Cells of the Q$Link bridge, in the trace extension area (an earlier scratch cell was reused by
// another early kernel path before the C side read it).
#ifndef Q9M_FLINK_BRIDGE_DESIRED
#define Q9M_FLINK_BRIDGE_DESIRED 0x154170UL
#define Q9M_FLINK_BRIDGE_NAME    0x154174UL
#define Q9M_FLINK_BRIDGE_SLOT    0x154178UL
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysFLinkSearchImpl
// Description:  Bridge for Q$Link: best match, link count + 1.
// Parameter:    none (bridge cells)
// Return:       Q9_u32                           slot, 0 if not found (also in the slot cell)
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_SysFLinkSearchImpl(void)
{
    Q9_u16 desired;
    Q9_u32 nameAddr;
    Q9_u32 slot;

    desired = (Q9_u16)Q9M_GetU32(Q9M_FLINK_BRIDGE_DESIRED);
    nameAddr = Q9M_GetU32(Q9M_FLINK_BRIDGE_NAME);
    slot = Q9M_ModDirFindSlotByName(
        desired, (const char *)(unsigned long)nameAddr, 1);
    if (slot != 0) {
        Q9_u16 cnt = Q9M_ModDirGetU16(slot + Q9M_MODDIR_LINKCNT_OFF);
        Q9M_ModDirSetU16(slot + Q9M_MODDIR_LINKCNT_OFF, (Q9_u16)(cnt + 1));
    }
    Q9M_SetU32(Q9M_FLINK_BRIDGE_SLOT, slot);
    return slot;
}


//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirUnlinkByHeader
// Description:  Q$UnLink: link count - 1 for the entry of a module header. At 0 a non-permanent
//               entry leaves the directory and its slot is freed; the module bytes themselves
//               are not freed here. Boot modules are permanent: a manager that links and
//               unlinks them at start must still find them later.
// Parameter:    Q9_u32 hdrAddr                   module header
// Return:       Q9_u32                           0 on success, 1 if not in the directory
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ModDirUnlinkByHeader(Q9_u32 hdrAddr)
{
    Q9_u32 slot = Q9M_GetU32(Q9M_MODDIR_HEAD_ADDR);
    Q9_u32 prev = 0;

    while (slot != 0) {
        if (Q9M_GetU32(slot + Q9M_MODDIR_HDRPTR_OFF) == hdrAddr) {
            Q9_u16 linkCnt = Q9M_ModDirGetU16(slot + Q9M_MODDIR_LINKCNT_OFF);

            if (linkCnt > 0)
                linkCnt--;
            Q9M_ModDirSetU16(slot + Q9M_MODDIR_LINKCNT_OFF, linkCnt);

            if (linkCnt == 0 &&
                (Q9M_ModDirGetU16(slot + Q9M_MODDIR_FLAGS_OFF) & Q9M_MODDIR_FLAG_PERM) == 0) {
                Q9_u32 next = Q9M_GetU32(slot + Q9M_MODDIR_NEXT_OFF);

                if (prev == 0)
                    Q9M_SetU32(Q9M_MODDIR_HEAD_ADDR, next);
                else
                    Q9M_SetU32(prev + Q9M_MODDIR_NEXT_OFF, next);

                Q9M_ModDirPoolFree(slot);
            }

            return 0;
        }

        prev = slot;
        slot = Q9M_GetU32(slot + Q9M_MODDIR_NEXT_OFF);
    }

    return 1;
}

#if defined(Q9M_MEMTRACE_ARENA)
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirResTotals
// Description:  Resource balance (development kernel): sum of link counts and number of entries.
//               Lost links show as growth of the sum.
// Parameter:    Q9_u32 *outLinks, *outEntries    receive the totals
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_ModDirResTotals(Q9_u32 *outLinks, Q9_u32 *outEntries)
{
    Q9_u32 slot = Q9M_GetU32(Q9M_MODDIR_HEAD_ADDR);
    Q9_u32 links = 0, entries = 0;

    while (slot != 0 && entries < 4096UL) {
        links += Q9M_ModDirGetU16(slot + Q9M_MODDIR_LINKCNT_OFF);
        entries++;
        slot = Q9M_GetU32(slot + Q9M_MODDIR_NEXT_OFF);
    }
    *outLinks = links;
    *outEntries = entries;
}
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirValidateAndAdd
// Description:  Q$VModul: validates a module and enters it. Three checks: sync word ($CD),
//               header parity ($EC), 24-bit CRC over the whole module including its CRC bytes
//               (polynomial $800063, start $FFFFFF, result must be $800FE3; else $E8). The size
//               is taken from the header once its parity is good: callers that load from disk
//               may pass a slightly larger buffer size. The buffer size stays the upper bound.
//               A second module of the same name gets its own entry; Q$Link picks the highest
//               revision.
//
//               Return value: an I/O manager reads the returned "directory entry" with fixed
//               offsets: +$00 module pointer (becomes its own result), +$0C a link count it
//               increments and decrements again, +$12 type/language. Neither the kernel's slot
//               nor the module header fit those offsets, so a separate 20-byte return buffer is
//               filled and returned; slot and header stay untouched.
// Parameter:    const Q9_u8 *hdr                 module
//               Q9_u32 size                      buffer size (D1.l)
//               Q9_u16 *outError                 receives the error number
// Return:       Q9_u32                           return buffer, 0 on failure
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ModDirValidateAndAdd(const Q9_u8 *hdr, Q9_u32 size, Q9_u16 *outError)
{
    Q9_u32 crc;
    Q9_u32 i;
    Q9_u32 realSize;
    Q9_u32 directorySlot;
    Q9_u16 tyLang;

    *outError = 0;

    // The header check assumes readable memory; reject null or too-short buffers first.
    if (hdr == 0 || size < 0x30UL) {
        *outError = Q9M_E_BMID;
        return 0;
    }

    if (!Q9M_CheckSyncWord(hdr, size)) {
        *outError = Q9M_E_BMID;
        return 0;
    }
    if (!Q9M_ValidModuleHeader(hdr, size)) {
        *outError = Q9M_E_BMHP;
        return 0;
    }

    realSize = Q9M_ReadU32BE(hdr + Q9M_MH_SIZE);
    if (realSize < 0x30UL || realSize > size) {
        *outError = Q9M_E_BMCRC;
        return 0;
    }
    tyLang = Q9M_GetU16BE((Q9_u32)(unsigned long)hdr + Q9M_MH_TYLANG);

    crc = 0xFFFFFFUL;
    for (i = 0; i < realSize; i++) {
        Q9_u32 bit;

        crc = (crc ^ ((Q9_u32)hdr[i] << 16)) & 0xFFFFFFUL;
        for (bit = 0; bit < 8; bit++) {
            if (crc & 0x800000UL)
                crc = ((crc << 1) ^ 0x800063UL) & 0xFFFFFFUL;
            else
                crc = (crc << 1) & 0xFFFFFFUL;
        }
    }
    if (crc != 0x00800FE3UL) {
        *outError = Q9M_E_BMCRC;
        return 0;
    }

    directorySlot = Q9M_ModDirAdd(hdr);
    if (directorySlot == 0) {
        *outError = Q9M_E_MEMFUL;
        return 0;
    }

    Q9M_SetU32(Q9M_VMODUL_RETBUF + 0x00UL, (Q9_u32)(unsigned long)hdr);
    Q9M_ModDirSetU16(Q9M_VMODUL_RETBUF + 0x0CUL, 0);
    Q9M_ModDirSetU16(Q9M_VMODUL_RETBUF + 0x12UL, tyLang);
    return (Q9_u32)Q9M_VMODUL_RETBUF;
}

// Q$VModul scratch cells, after the Q$RetPD cells ($161C..$1628, q9m68k_iopath.c) and before
// the marker table of Q$SSvc.
#ifndef Q9M_VMODUL_SCRATCH_HDR
#define Q9M_VMODUL_SCRATCH_HDR     0x162CUL   // Q9_u32: A0 in = module
#define Q9M_VMODUL_SCRATCH_SIZE    0x1630UL   // Q9_u32: D1.l in = size
#define Q9M_VMODUL_SCRATCH_ENTRY   0x1634UL   // Q9_u32: A2 out = directory entry
#define Q9M_VMODUL_SCRATCH_ERROR   0x1638UL   // Q9_u32: D1.w out on error
#define Q9M_VMODUL_SCRATCH_SUCCESS 0x163CUL   // Q9_u32: 0 = failure, 1 = success
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysVModulImpl
// Description:  Bridge for Q$VModul (with a module-load trace event in the development kernel).
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysVModulImpl(void)
{
    Q9_u32 hdrAddr = Q9M_GetU32(Q9M_VMODUL_SCRATCH_HDR);
    Q9_u32 size    = Q9M_GetU32(Q9M_VMODUL_SCRATCH_SIZE);
    Q9_u32 entry;
    Q9_u16 err = 0;

    entry = Q9M_ModDirValidateAndAdd((const Q9_u8 *)hdrAddr, size, &err);
#if Q9M_MEMTRACE_COMPILETIME
    Q9M_MemTraceSetModule(hdrAddr);
    Q9M_MemTraceEmit(Q9M_MEMTRACE_OP_MODULE_LOAD, size, hdrAddr, size,
                     entry != 0 ? 0UL : (Q9_u32)err, 0UL);
    Q9M_MemTraceClearModule();
#endif
    if (entry != 0) {
        Q9M_SetU32(Q9M_VMODUL_SCRATCH_ENTRY, entry);
        Q9M_SetU32(Q9M_VMODUL_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_VMODUL_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_VMODUL_SCRATCH_SUCCESS, 0UL);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirUnloadByName
// Description:  Q$UnLoad (callcode $1D): Q$UnLink by name. Same search as Q$Link, same count
//               down as Q$UnLink.
// Parameter:    Q9_u16 desiredTyLang             filter (D0.w)
//               const char *name                 name (A0)
//               Q9_u16 *outError                 receives the error number
// Return:       Q9_u32                           1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ModDirUnloadByName(Q9_u16 desiredTyLang, const char *name,
                              Q9_u16 *outError)
{
    Q9_u32 slot;
    Q9_u32 hdrAddr;

    *outError = 0;

    if (name == 0) {
        *outError = Q9M_E_MNF;
        return 0;
    }

    slot = Q9M_ModDirFindSlotByName(desiredTyLang, name, 1);
    if (slot == 0) {
        *outError = Q9M_E_MNF;
        return 0;
    }

    hdrAddr = Q9M_GetU32(slot + Q9M_MODDIR_HDRPTR_OFF);
    if (Q9M_ModDirUnlinkByHeader(hdrAddr) != 0) {
        *outError = Q9M_E_MNF;
        return 0;
    }
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysUnloadImpl
// Description:  Bridge for Q$UnLoad.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysUnloadImpl(void)
{
    Q9_u16 err = 0;

    if (Q9M_ModDirUnloadByName((Q9_u16)Q9M_GetU32(Q9M_UNLOAD_SCRATCH_TYLANG),
                               (const char *)Q9M_GetU32(Q9M_UNLOAD_SCRATCH_NAME),
                               &err)) {
        Q9M_SetU32(Q9M_UNLOAD_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_UNLOAD_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_UNLOAD_SCRATCH_SUCCESS, 0UL);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_CrcAccumulate
// Description:  Q$CRC (callcode $17): 24-bit module CRC, continued over several calls (the
//               accumulator starts at -1; the high 8 bits are unused). Over a whole module
//               including its three CRC bytes the result is $800FE3 (checked by the host test).
//               Byte-wise table-free form.
// Parameter:    Q9_u32 accum                     accumulator (D1.l)
//               Q9_u32 addr                      data (A0)
//               Q9_u32 count                     bytes (D0.l)
// Return:       Q9_u32                           new accumulator
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_CrcAccumulate(Q9_u32 accum, Q9_u32 addr, Q9_u32 count)
{
    const volatile Q9_u8 *p = (const volatile Q9_u8 *)addr;
    Q9_u32 c0 = (accum >> 16) & 0xFFUL;
    Q9_u32 c1 = (accum >> 8) & 0xFFUL;
    Q9_u32 c2 = accum & 0xFFUL;
    Q9_u32 i;

    for (i = 0; i < count; ++i) {
        Q9_u32 a = ((Q9_u32)p[i] ^ c0) & 0xFFUL;

        c0 = c1;
        c1 = c2;
        c1 ^= (a >> 7) & 0xFFUL;
        c2 = (a << 1) & 0xFFUL;
        c1 ^= (a >> 2) & 0xFFUL;
        c2 ^= (a << 6) & 0xFFUL;
        a ^= (a << 1) & 0xFFUL;
        a ^= (a << 2) & 0xFFUL;
        a ^= (a << 4) & 0xFFUL;
        a &= 0xFFUL;
        if (a & 0x80UL) {
            c0 ^= 0x80UL;
            c2 ^= 0x21UL;
        }
    }

    return (c0 << 16) | (c1 << 8) | c2;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysCrcImpl
// Description:  Bridge for Q$CRC.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysCrcImpl(void)
{
    Q9M_SetU32(Q9M_CRC_SCRATCH_ACCUM,
               Q9M_CrcAccumulate(Q9M_GetU32(Q9M_CRC_SCRATCH_ACCUM),
                                 Q9M_GetU32(Q9M_CRC_SCRATCH_ADDR),
                                 Q9M_GetU32(Q9M_CRC_SCRATCH_COUNT)));
}

// Module header: 48 bytes, the last word ($2E) is the header parity; the last three module
// bytes are the CRC.
#define Q9M_MH_HEADER_SIZE 0x30UL
#define Q9M_MH_PARITY      0x2EUL
#define Q9M_MH_CRC_SIZE    3UL

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModSetCRC
// Description:  Q$SetCRC (callcode $26): sets header parity and then the CRC (which must cover
//               the new parity). Only sync word and size are checked. The parity makes the XOR
//               of all header words $FFFF; the CRC is stored complemented.
// Parameter:    Q9_u32 modAddr                   module (A0)
//               Q9_u16 *outError                 receives the error number
// Return:       Q9_u32                           1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ModSetCRC(Q9_u32 modAddr, Q9_u16 *outError)
{
    volatile Q9_u8 *m = (volatile Q9_u8 *)modAddr;
    Q9_u32 size;
    Q9_u32 parity = 0;
    Q9_u32 crc;
    Q9_u32 i;

    *outError = 0;

    if (modAddr == 0 || (modAddr & 1UL) != 0) {
        *outError = Q9M_E_BMID;
        return 0;
    }
    if (m[0] != 0x4A || m[1] != 0xFC) {
        *outError = Q9M_E_BMID;
        return 0;
    }

    size = ((Q9_u32)m[Q9M_MH_SIZE] << 24) | ((Q9_u32)m[Q9M_MH_SIZE + 1] << 16) |
           ((Q9_u32)m[Q9M_MH_SIZE + 2] << 8) | (Q9_u32)m[Q9M_MH_SIZE + 3];
    if (size < Q9M_MH_HEADER_SIZE + Q9M_MH_CRC_SIZE) {
        *outError = Q9M_E_BMID;
        return 0;
    }

    for (i = 0; i < Q9M_MH_PARITY; i += 2)
        parity ^= ((Q9_u32)m[i] << 8) | (Q9_u32)m[i + 1];
    parity = (~parity) & 0xFFFFUL;
    m[Q9M_MH_PARITY]     = (Q9_u8)(parity >> 8);
    m[Q9M_MH_PARITY + 1] = (Q9_u8)parity;

    crc = Q9M_CrcAccumulate(0xFFFFFFFFUL, modAddr, size - Q9M_MH_CRC_SIZE);
    m[size - 3] = (Q9_u8)(((crc >> 16) & 0xFFUL) ^ 0xFFUL);
    m[size - 2] = (Q9_u8)(((crc >> 8) & 0xFFUL) ^ 0xFFUL);
    m[size - 1] = (Q9_u8)((crc & 0xFFUL) ^ 0xFFUL);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysSetCRCImpl
// Description:  Bridge for Q$SetCRC.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysSetCRCImpl(void)
{
    Q9_u16 err = 0;

    if (Q9M_ModSetCRC(Q9M_GetU32(Q9M_SETCRC_SCRATCH_ADDR), &err)) {
        Q9M_SetU32(Q9M_SETCRC_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_SETCRC_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_SETCRC_SCRATCH_SUCCESS, 0UL);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirCopyOut
// Description:  Q$GModDr (callcode $1A): copy of the module directory for tools, one OS-9 record
//               (struct mod_dir: md_mptr, md_group, md_static, md_link, md_mchk) per module,
//               whole records only. The kernel's own entries (chain pointer first) would make
//               every tool read the chain pointer as the module header.
// Parameter:    Q9_u32 bufAddr                   buffer (A0)
//               Q9_u32 maxBytes                  buffer size (D1.l)
// Return:       Q9_u32                           bytes copied (0 is valid)
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ModDirCopyOut(Q9_u32 bufAddr, Q9_u32 maxBytes)
{
    volatile Q9_u8 *dst = (volatile Q9_u8 *)bufAddr;
    Q9_u32 slot = Q9M_GetU32(Q9M_MODDIR_HEAD_ADDR);
    Q9_u32 written = 0;

    if (bufAddr == 0)
        return 0;

    while (slot != 0 && written + Q9M_MODDIR_ENTRY_BYTES <= maxBytes) {
        Q9_u32 record = bufAddr + written;
        Q9_u32 header = Q9M_GetU32(slot + Q9M_MODDIR_HDRPTR_OFF);
        Q9_u32 i;

        for (i = 0; i < Q9M_MODDIR_ENTRY_BYTES; ++i)
            dst[written + i] = 0;
        Q9M_SetU32(record + Q9M_GMODDR_MPTR_OFF, header);
        Q9M_SetU32(record + Q9M_GMODDR_GROUP_OFF, header);
        Q9M_SetU32(record + Q9M_GMODDR_STATIC_OFF, 0);
        Q9M_ModDirSetU16(record + Q9M_GMODDR_LINK_OFF,
                         Q9M_ModDirGetU16(slot + Q9M_MODDIR_LINKCNT_OFF));
        Q9M_ModDirSetU16(record + Q9M_GMODDR_MCHK_OFF, 0);

        written += Q9M_MODDIR_ENTRY_BYTES;
        slot = Q9M_GetU32(slot + Q9M_MODDIR_NEXT_OFF);
    }

    return written;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysGModDrImpl
// Description:  Bridge for Q$GModDr.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysGModDrImpl(void)
{
    Q9M_SetU32(Q9M_GMODDR_SCRATCH_COUNT,
               Q9M_ModDirCopyOut(Q9M_GetU32(Q9M_GMODDR_SCRATCH_BUF),
                                 Q9M_GetU32(Q9M_GMODDR_SCRATCH_COUNT)));
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModCreateData
// Description:  Q$DatMod (callcode $25): creates a data module: 48-byte header, data, name,
//               3 CRC bytes, rounded up to 16 bytes, everything cleared first. The module gets
//               a valid CRC right away (an entry with CRC 0 would be refused by the directory);
//               whoever changes the data renews it with Q$SetCRC. The memory color (D4.l) is
//               ignored: there is only one memory area. The name ends at the first non-name
//               character, as for Q$Link, so the module is found by exactly that name.
// Parameter:    Q9_u32 dataSize                  data size without header and CRC (D0.l)
//               Q9_u16 attrRev                   attributes/revision (D1.w)
//               Q9_u16 access                    access rights (D2.w)
//               Q9_u16 tyLang                    type/language (D3.w)
//               Q9_u32 namePtr                   name (A0)
//               Q9_u32 *outHdr, *outData, *outPastName   receive header (A2), data (A1),
//                                                address behind the name (A0)
//               Q9_u16 *outError                 receives the error number
// Return:       Q9_u32                           1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ModCreateData(Q9_u32 dataSize, Q9_u16 attrRev, Q9_u16 access,
                         Q9_u16 tyLang, Q9_u32 namePtr,
                         Q9_u32 *outHdr, Q9_u32 *outData, Q9_u32 *outPastName,
                         Q9_u16 *outError)
{
    const volatile Q9_u8 *name = (const volatile Q9_u8 *)namePtr;
    Q9_u32 nameLen = 0;
    Q9_u32 nameOff;
    Q9_u32 total;
    Q9_u32 hdr;
    Q9_u32 i;
    Q9_u32 crc;

    *outHdr = 0;
    *outData = 0;
    *outPastName = namePtr;
    *outError = 0;

    if (namePtr == 0) {
        *outError = Q9M_E_BNAM;
        return 0;
    }

    while (nameLen < 64 && Q9M_ModDirIsNameChar((Q9_u8)name[nameLen]))
        nameLen++;

    if (nameLen == 0) {
        *outError = Q9M_E_BNAM;
        return 0;
    }

    nameOff = Q9M_MH_HEADER_SIZE + dataSize;
    total = nameOff + nameLen + Q9M_MH_CRC_SIZE;
    total = (total + 15UL) & ~15UL;      // allocation granularity

    hdr = Q9M_AllocMem(total);
    if (hdr == 0) {
        *outError = Q9M_E_MEMFUL;
        return 0;
    }

    for (i = 0; i < total; ++i)
        Q9M_SetU8(hdr + i, 0);           // header and data cleared

    Q9M_SetU8(hdr + 0, 0x4A);            // sync word
    Q9M_SetU8(hdr + 1, 0xFC);
    Q9M_SetU8(hdr + Q9M_MH_SIZE + 0, (Q9_u8)((total >> 24) & 0xFFUL));
    Q9M_SetU8(hdr + Q9M_MH_SIZE + 1, (Q9_u8)((total >> 16) & 0xFFUL));
    Q9M_SetU8(hdr + Q9M_MH_SIZE + 2, (Q9_u8)((total >> 8) & 0xFFUL));
    Q9M_SetU8(hdr + Q9M_MH_SIZE + 3, (Q9_u8)(total & 0xFFUL));
    Q9M_SetU8(hdr + Q9M_MH_NAME + 0, (Q9_u8)((nameOff >> 24) & 0xFFUL));
    Q9M_SetU8(hdr + Q9M_MH_NAME + 1, (Q9_u8)((nameOff >> 16) & 0xFFUL));
    Q9M_SetU8(hdr + Q9M_MH_NAME + 2, (Q9_u8)((nameOff >> 8) & 0xFFUL));
    Q9M_SetU8(hdr + Q9M_MH_NAME + 3, (Q9_u8)(nameOff & 0xFFUL));
    Q9M_SetU8(hdr + 0x10, (Q9_u8)((access >> 8) & 0xFFU));   // access rights
    Q9M_SetU8(hdr + 0x11, (Q9_u8)(access & 0xFFU));
    Q9M_SetU8(hdr + 0x12, (Q9_u8)((tyLang >> 8) & 0xFFU));   // type
    Q9M_SetU8(hdr + 0x13, (Q9_u8)(tyLang & 0xFFU));          // language
    Q9M_SetU8(hdr + 0x14, (Q9_u8)((attrRev >> 8) & 0xFFU));  // attributes
    Q9M_SetU8(hdr + 0x15, (Q9_u8)(attrRev & 0xFFU));         // revision

    for (i = 0; i < nameLen; ++i)
        Q9M_SetU8(hdr + nameOff + i, (Q9_u8)name[i]);

    // Header parity and CRC, the same computation as Q$SetCRC.
    {
        Q9_u32 parity = 0;

        for (i = 0; i < Q9M_MH_PARITY; i += 2)
            parity ^= ((Q9_u32)Q9M_GetU8Raw(hdr + i) << 8) | (Q9_u32)Q9M_GetU8Raw(hdr + i + 1);
        parity = (~parity) & 0xFFFFUL;
        Q9M_SetU8(hdr + Q9M_MH_PARITY, (Q9_u8)(parity >> 8));
        Q9M_SetU8(hdr + Q9M_MH_PARITY + 1, (Q9_u8)parity);
    }

    crc = Q9M_CrcAccumulate(0xFFFFFFFFUL, hdr, total - Q9M_MH_CRC_SIZE);
    Q9M_SetU8(hdr + total - 3, (Q9_u8)(((crc >> 16) & 0xFFUL) ^ 0xFFUL));
    Q9M_SetU8(hdr + total - 2, (Q9_u8)(((crc >> 8) & 0xFFUL) ^ 0xFFUL));
    Q9M_SetU8(hdr + total - 1, (Q9_u8)((crc & 0xFFUL) ^ 0xFFUL));

    if (Q9M_ModDirValidateAndAdd((const Q9_u8 *)hdr, total, outError) == 0) {
        Q9M_FreeMem(hdr, total);
        return 0;
    }

    *outHdr = hdr;
    *outData = hdr + Q9M_MH_HEADER_SIZE;
    *outPastName = namePtr + nameLen;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysDatModImpl
// Description:  Bridge for Q$DatMod; without a type/language a data module is created.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysDatModImpl(void)
{
    Q9_u32 hdr = 0, data = 0, past = 0;
    Q9_u16 err = 0;
    Q9_u16 tyLang = (Q9_u16)Q9M_GetU32(Q9M_DATMOD_SCRATCH_TYLANG);

    if (tyLang == 0)
        tyLang = (Q9_u16)(Q9M_MT_DATA << 8);

    if (Q9M_ModCreateData(Q9M_GetU32(Q9M_DATMOD_SCRATCH_SIZE),
                          (Q9_u16)Q9M_GetU32(Q9M_DATMOD_SCRATCH_ATTREV),
                          (Q9_u16)Q9M_GetU32(Q9M_DATMOD_SCRATCH_ACCESS),
                          tyLang,
                          Q9M_GetU32(Q9M_DATMOD_SCRATCH_NAME),
                          &hdr, &data, &past, &err)) {
        Q9M_SetU32(Q9M_DATMOD_SCRATCH_SIZE, (Q9_u32)tyLang);
        Q9M_SetU32(Q9M_DATMOD_SCRATCH_NAME, past);
        Q9M_SetU32(Q9M_DATMOD_SCRATCH_DATA, data);
        Q9M_SetU32(Q9M_DATMOD_SCRATCH_HDR, hdr);
        Q9M_SetU32(Q9M_DATMOD_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_DATMOD_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_DATMOD_SCRATCH_SUCCESS, 0UL);
    }
}
