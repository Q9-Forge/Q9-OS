//-------------------------------------------------------------------------------------------------
// File:         q9m68k_tables.c
//
// Description:  Kernel tables built at start-up from one arena block, in this order: system and
//               user dispatch tables (SYSDIS, USRDIS), module directory, process descriptor
//               pool, path descriptor pool. The sizes come from the init module.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-27| 0.11| Descriptor size from q9m68k_config.h                                     | cla
// 26-11-28| 0.12| Descriptor size from the system stack size of the init module ($7E)     | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Init module fields used: $38 number of processes, $3A number of paths, $62 module directory
// size, all below $7C (q9m68k_cinit.c has already checked that the module is that long); $7E
// system stack size, only if the module is long enough for it.
//
// Sizes:
// - SYSDIS and USRDIS: $800 bytes each (256 routines + 256 data pointers).
// - Module directory entry: 16 bytes.
// - Process descriptor: fields $000..$3FF, then the system stack of the process. External
//   modules work on fields far into the descriptor (the process path table at $168, a
//   pre-emption counter at $3AC), so the fields part has the full compatible size. Only the I/O
//   area is laid out compatibly; the rest is the kernel's own. Size as in the reference kernel:
//   D_ProcSz = $400 + stack size (init $7E, at least Q9M_SYSSTK_MIN), rounded up; the C kernel
//   adds Q9M_SYSSTK_RESERVE (q9m68k_config.h).
// - Path descriptor: 256 bytes. An I/O manager copies the device options to +$80 (up to $80
//   bytes) and reads the driver name from there.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

extern Q9_u32 Q9M_AllocMem(Q9_u32 requestedSize);

#ifndef Q9_D_SYSDIS
#define Q9_D_SYSDIS 0x3A4UL   // see q9m68k_sysglob.h; a host test may override it
#endif
#ifndef Q9_D_USRDIS
#define Q9_D_USRDIS 0x3A8UL
#endif
#ifndef Q9_D_MODDIR
#define Q9_D_MODDIR 0x03CUL   // start pointer, see q9m68k_sysglob.h
#endif
// End pointer, directly behind the start pointer. A 64-bit test host overrides it, because a
// write of its eight-byte Q9_u32 to Q9_D_MODDIR would overwrite "+4".
#ifndef Q9_D_MODDIR_END
#define Q9_D_MODDIR_END (Q9_D_MODDIR + 4)
#endif

#define Q9M_SYSDIS_SIZE       0x800UL
#define Q9M_USRDIS_SIZE       0x800UL
#define Q9M_MODDIR_ENTRY_SIZE 16UL

#define Q9M_INIT_OFF_PROCS    0x38UL   // init module: number of processes
#define Q9M_INIT_OFF_PATHS    0x3AUL   // init module: number of paths
#define Q9M_INIT_OFF_MDIRSZ   0x62UL   // init module: module directory size

// Q9M_PROCDESC_SIZE: q9m68k_config.h (fields and system stack of a process)
#define Q9M_PATHDESC_SIZE     256UL

// Kernel cells after Q9M_CpuCount ($1200, q9m68k_cinit.c). They are 8 bytes apart, so they do
// not overlap on a 64-bit test host either.
#ifndef Q9M_PROCPOOL_BASE_ADDR
#define Q9M_PROCPOOL_BASE_ADDR 0x1204UL
#endif
#ifndef Q9M_PROCPOOL_FREE_ADDR
#define Q9M_PROCPOOL_FREE_ADDR 0x120CUL
#endif
#ifndef Q9M_PATHPOOL_BASE_ADDR
#define Q9M_PATHPOOL_BASE_ADDR 0x1214UL
#endif
#ifndef Q9M_PATHPOOL_FREE_ADDR
#define Q9M_PATHPOOL_FREE_ADDR 0x121CUL
#endif

// Number of process descriptors; a scan over the pool (Q$Wait) needs its limit.
#ifndef Q9M_PROCPOOL_COUNT_ADDR
#define Q9M_PROCPOOL_COUNT_ADDR 0x1220UL
#endif

// Free list of module directory entries (after Q9M_TrapHandlerScratch at $1230). The head of
// the active directory list belongs to q9m68k_moddir.c but is cleared here with the rest.
#ifndef Q9M_MODDIR_FREE_ADDR
#define Q9M_MODDIR_FREE_ADDR 0x1234UL
#endif
#ifndef Q9M_MODDIR_HEAD_ADDR
#define Q9M_MODDIR_HEAD_ADDR 0x1238UL
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_GetU16
// Description:  Reads a big-endian word from module data byte by byte: correct on a little-
//               endian host and safe at odd addresses on a 68000. Kernel cells are written
//               with a plain cast (same writer and reader).
// Parameter:    Q9_u32 addr                      address
// Return:       Q9_u16                           value
//-------------------------------------------------------------------------------------------------
static Q9_u16 Q9M_GetU16(Q9_u32 addr)
{
    const Q9_u8 *p = (const Q9_u8 *)addr;
    return (Q9_u16)((p[0] << 8) | p[1]);
}

static void Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_BuildFreeList
// Description:  Chains equally sized slots into a free list (first long of a slot = next free
//               slot, 0 = end). A running offset is used instead of "i * slotSize": the 68000
//               has no 32-bit multiply, and the call into the runtime helper is avoided.
// Parameter:    Q9_u32 base                      first slot
//               Q9_u32 slotSize                  slot size
//               Q9_u32 count                     number of slots
//               Q9_u32 freeHeadAddr              cell that receives the list head
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_BuildFreeList(Q9_u32 base, Q9_u32 slotSize, Q9_u32 count, Q9_u32 freeHeadAddr)
{
    Q9_u32 i;
    Q9_u32 offset;

    if (count == 0) {
        Q9M_SetU32(freeHeadAddr, 0);
        return;
    }

    offset = 0;
    for (i = 0; i < count - 1; i++) {
        Q9M_SetU32(base + offset, base + offset + slotSize);
        offset += slotSize;
    }
    Q9M_SetU32(base + offset, 0);

    Q9M_SetU32(freeHeadAddr, base);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcDescSizeFromInit
// Description:  Size of a process descriptor from the init module, as the reference kernel:
//               $400 + system stack size, rounded up. A stack size below Q9M_SYSSTK_MIN (or an
//               init module too short to hold it) is replaced by the minimum.
// Parameter:    const Q9_u8 *initMod             init module
//               Q9_u32 initLen                   bytes available from the init module start
//               Q9_u32 *outIgnored               receives 1 if the init value was too small
// Return:       Q9_u32                           descriptor size
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcDescSizeFromInit(const Q9_u8 *initMod, Q9_u32 initLen, Q9_u32 *outIgnored)
{
    Q9_u32 stack = Q9M_SYSSTK_MIN;
    Q9_u32 size;

    *outIgnored = 0;
    if (initLen >= Q9M_INIT_OFF_SYSSTK + 2UL) {
        stack = Q9M_GetU16((Q9_u32)(unsigned long)initMod + Q9M_INIT_OFF_SYSSTK);
        if (stack < Q9M_SYSSTK_MIN) {
            stack = Q9M_SYSSTK_MIN;
            *outIgnored = 1;
        }
    }
    size = Q9M_PROCDESC_FIXED + stack + Q9M_SYSSTK_RESERVE;
    size = (size + Q9M_PROCDESC_ROUND - 1UL) & ~(Q9M_PROCDESC_ROUND - 1UL);
    if (size > 0xFFF0UL)
        size = 0xFFF0UL;                               // D_ProcSz is a word
    return size;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SetupTables
// Description:  Reads the table sizes from the init module, sets D_ProcSz, allocates one block
//               and divides it.
// Parameter:    const Q9_u8 *initMod             init module, already validated and at least
//                                                $7C bytes long (checked by the caller)
//               Q9_u32 initLen                   bytes available from the init module start
// Return:       Q9_u32                           0 on success, 1 if the allocation failed, 2 on
//                                                success with the stack size of the init module
//                                                ignored (too small; the caller warns)
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_SetupTables(const Q9_u8 *initMod, Q9_u32 initLen)
{
    Q9_u32 initAddr  = (Q9_u32)(unsigned long)initMod;
    Q9_u16 procs     = Q9M_GetU16(initAddr + Q9M_INIT_OFF_PROCS);
    Q9_u16 paths     = Q9M_GetU16(initAddr + Q9M_INIT_OFF_PATHS);
    Q9_u16 mdirSz    = Q9M_GetU16(initAddr + Q9M_INIT_OFF_MDIRSZ);
    Q9_u32 ignored;
    Q9_u32 descSize  = Q9M_ProcDescSizeFromInit(initMod, initLen, &ignored);

    Q9_u32 moddirSize   = (Q9_u32)mdirSz * Q9M_MODDIR_ENTRY_SIZE;
    Q9_u32 procPoolSize = (Q9_u32)procs  * descSize;
    Q9_u32 pathPoolSize = (Q9_u32)paths  * Q9M_PATHDESC_SIZE;
    Q9_u32 totalSize    = Q9M_SYSDIS_SIZE + Q9M_USRDIS_SIZE + moddirSize + procPoolSize + pathPoolSize;

    Q9_u32 block = Q9M_AllocMem(totalSize);
    Q9_u32 cursor;

    if (block == 0)
        return 1;

    // Every user of the descriptor size reads it from here (q9m68k_config.h).
    *(volatile Q9_u16 *)Q9_D_PROCSZ_ADDR = (Q9_u16)descSize;
    cursor = block;

    // Dispatch tables start cleared, so a call into an empty slot jumps to 0 and not into
    // random memory. The services are entered later by q9m68k_cinit.c and Q$SSvc.
    {
        Q9_u32 i;
        for (i = 0; i < Q9M_SYSDIS_SIZE + Q9M_USRDIS_SIZE; i += 4)
            Q9M_SetU32(cursor + i, 0);
    }

    Q9M_SetU32(Q9_D_SYSDIS, cursor);
    cursor += Q9M_SYSDIS_SIZE;

    Q9M_SetU32(Q9_D_USRDIS, cursor);
    cursor += Q9M_USRDIS_SIZE;

    Q9M_SetU32(Q9_D_MODDIR, cursor);
    Q9M_SetU32(Q9_D_MODDIR_END, cursor + moddirSize);
    // The directory entries are a free list too; Q9M_ModDirAdd (q9m68k_moddir.c) takes from it.
    Q9M_BuildFreeList(cursor, Q9M_MODDIR_ENTRY_SIZE, mdirSz, Q9M_MODDIR_FREE_ADDR);
    Q9M_SetU32(Q9M_MODDIR_HEAD_ADDR, 0);                 // active directory list starts empty
    cursor += moddirSize;

    Q9M_SetU32(Q9M_PROCPOOL_BASE_ADDR, cursor);
    // Clear the process pool: Q$Wait (q9m68k_procend.c) recognizes a foreign slot only by its
    // parent field (+$04), and Q9M_AllocMem does not return cleared memory. This must run
    // before the free list is built, or it would erase the links.
    {
        Q9_u32 i;
        for (i = 0; i < procPoolSize; i += 4)
            Q9M_SetU32(cursor + i, 0);
    }
    Q9M_BuildFreeList(cursor, descSize, procs, Q9M_PROCPOOL_FREE_ADDR);
    Q9M_SetU32(Q9M_PROCPOOL_COUNT_ADDR, (Q9_u32)procs);
    cursor += procPoolSize;

    Q9M_SetU32(Q9M_PATHPOOL_BASE_ADDR, cursor);
    Q9M_BuildFreeList(cursor, Q9M_PATHDESC_SIZE, paths, Q9M_PATHPOOL_FREE_ADDR);
    cursor += pathPoolSize;

    return ignored ? 2 : 0;
}
