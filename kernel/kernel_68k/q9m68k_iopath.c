//-------------------------------------------------------------------------------------------------
// File:         q9m68k_iopath.c
//
// Description:  Path descriptors and path name services: Q$AllPD, Q$RetPD, Q$FindPD, Q$PrsNam,
//               Q$CmpNam and the native path layer (Q$Open, process path table, close, read).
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
// Q$Open: D0.b access mode (bit 0 read, 1 write, 2 execute, 4 append, 6 non-sharable,
// 7 directory), A0 path name. Out: D0.w path number, A0 behind the name; on error carry and
// D1.w. The lowest free number of the process is used.
//
// The native layer does not resolve devices or files yet; that is the job of the file managers.
// It checks the path syntax, classifies a small fixed name space and keeps the result in the
// descriptor, so later read/write/status dispatch has a defined state to work on.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

#ifndef Q9M_PATHPOOL_BASE_ADDR
#define Q9M_PATHPOOL_BASE_ADDR 0x1214UL
#endif
#ifndef Q9M_PATHPOOL_FREE_ADDR
#define Q9M_PATHPOOL_FREE_ADDR 0x121CUL
#endif
// Must match the slot size of the pool (q9m68k_tables.c): the whole descriptor is cleared on
// allocation, and the file managers read fields far beyond the first bytes.
#ifndef Q9M_PATHDESC_SIZE
#define Q9M_PATHDESC_SIZE 256UL
#endif

// Path descriptor (256 bytes):
//   +$00 (2)    free: next pointer (4 bytes); allocated: descriptor number (the I/O manager
//               checks it against the table index)
//   +$02 (1)    access mode; the I/O manager refuses every read/write if it does not match
//   +$00..+$7F  file manager area (e.g. +$0E target buffer)
//   +$04/+$06/+$08/+$0C  native fields: reference count, object kind, position, object id
//   +$80..+$FF  options, filled from the device descriptor at open (e.g. +$81 upper case,
//               the special characters from +$89)
#define Q9M_PATHDESC_NUM_OFF  0x00UL
#define Q9M_PATHDESC_MODE_OFF 0x02UL
#define Q9M_PATHDESC_REF_OFF  0x04UL       // native open reference count
#define Q9M_PATHDESC_KIND_OFF 0x06UL       // native object kind
#define Q9M_PATHDESC_POS_OFF  0x08UL       // native logical file position
#define Q9M_PATHDESC_OBJECT_OFF 0x0CUL     // native backend object id

// Native object kinds. UNRESOLVED is a valid state: accepting a name and dispatching it to a
// device or file manager are separate steps.
#define Q9M_PATH_KIND_UNRESOLVED 0U
#define Q9M_PATH_KIND_CONSOLE    1U
#define Q9M_PATH_KIND_FILESYSTEM 2U
#define Q9M_PATH_KIND_DIRECTORY  3U

#define Q9M_NATIVE_OBJECT_NONE   0U
#define Q9M_NATIVE_OBJECT_TERM   1U
#define Q9M_NATIVE_OBJECT_DD     2U
#define Q9M_NATIVE_OBJECT_SYS    3U
#define Q9M_NATIVE_OBJECT_MOTD   4U

// Operation ids of the native backend boundary.
#define Q9M_NATIVE_OP_READ    1U
#define Q9M_NATIVE_OP_WRITE   2U
#define Q9M_NATIVE_OP_READLN  3U
#define Q9M_NATIVE_OP_WRITELN 4U
#define Q9M_NATIVE_OP_GETSTAT 5U
#define Q9M_NATIVE_OP_SETSTAT 6U
#define Q9M_NATIVE_OP_SEEK    7U
#define Q9M_NATIVE_OP_CLOSE   8U

#define Q9M_E_BPNAM  0x00D7U   // bad path name
#define Q9M_E_BMODE  0x00CBU   // bad mode
#define Q9M_E_BPNUM  0x00C9U   // bad path number
#define Q9M_E_UNKSVC 0x00D0U   // unknown service
#define Q9M_E_MNF    0x00DDU   // not found
#define Q9M_E_PTHFUL 0x00C8U   // path table full

// The current process owns the path table (P$Path, 32 big-endian words).
#ifndef Q9_D_PROC
#define Q9_D_PROC              0x04CUL      // current process descriptor
#endif
#ifndef Q9M_PROCDESC_PATH_OFF
#define Q9M_PROCDESC_PATH_OFF  0x168UL
#endif
#ifndef Q9M_PROCDESC_PATH_COUNT
#define Q9M_PROCDESC_PATH_COUNT 32UL
#endif

// Q$RetPD scratch cells.
#ifndef Q9M_RETPD_SCRATCH_DBTIN
#define Q9M_RETPD_SCRATCH_DBTIN   0x161CUL   // Q9_u32: A0 in = table
#define Q9M_RETPD_SCRATCH_NUMIN   0x1620UL   // Q9_u32: D0.w in = number
#define Q9M_RETPD_SCRATCH_ERROR   0x1624UL   // Q9_u32: D1.w out on error
#define Q9M_RETPD_SCRATCH_SUCCESS 0x1628UL   // Q9_u32: 0 = failure / 1 = ok
#endif

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_PathPoolAlloc
// Description:  Takes a descriptor from the path free list.
// Parameter:    none
// Return:       Q9_u32                           descriptor, 0 if the pool is used up
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_PathPoolAlloc(void)
{
    Q9_u32 head = Q9M_GetU32(Q9M_PATHPOOL_FREE_ADDR);

    if (head == 0)
        return 0;

    Q9M_SetU32(Q9M_PATHPOOL_FREE_ADDR, Q9M_GetU32(head));
    return head;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_PathPoolFree
// Description:  Puts a descriptor back at the front of the free list (the next pointer takes
//               the place of the number at offset 0). A host test can replace the write with a
//               hook: there the pointer comes from a 4-byte table slot and cannot be used.
// Parameter:    Q9_u32 desc                      descriptor
// Return:       void
//-------------------------------------------------------------------------------------------------
static void Q9M_PathPoolFree(Q9_u32 desc)
{
#ifdef Q9M_TEST_PATHPOOL_FREE_HOOK
    Q9M_TEST_PATHPOOL_FREE_HOOK(desc);
#else
    Q9M_SetU32(desc, Q9M_GetU32(Q9M_PATHPOOL_FREE_ADDR));
    Q9M_SetU32(Q9M_PATHPOOL_FREE_ADDR, desc);
#endif
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ReadU16BE / Q9M_WriteU16BE / Q9M_ReadU32BE_At / Q9M_WriteU32BE_At
// Description:  Byte-wise big-endian access to descriptor and table fields. The table slots are
//               exactly 4 bytes wide; a 64-bit host would overwrite the neighbour slot with a
//               Q9_u32 store.
// Parameter:    Q9_u32 addr                      address
//               value                            value (write only)
// Return:       value (read only)
//-------------------------------------------------------------------------------------------------
static Q9_u16 Q9M_ReadU16BE(Q9_u32 addr)
{
    const volatile unsigned char *p = (const volatile unsigned char *)addr;
    return (Q9_u16)(((Q9_u16)p[0] << 8) | (Q9_u16)p[1]);
}

static void Q9M_WriteU16BE(Q9_u32 addr, Q9_u16 value)
{
    volatile unsigned char *p = (volatile unsigned char *)addr;
    p[0] = (unsigned char)((value >> 8) & 0xFFU);
    p[1] = (unsigned char)(value & 0xFFU);
}

static Q9_u32 Q9M_ReadU32BE_At(Q9_u32 addr)
{
    const volatile unsigned char *p = (const volatile unsigned char *)addr;
    return ((Q9_u32)p[0] << 24) | ((Q9_u32)p[1] << 16)
         | ((Q9_u32)p[2] << 8)  | (Q9_u32)p[3];
}

static void Q9M_WriteU32BE_At(Q9_u32 addr, Q9_u32 value)
{
    volatile unsigned char *p = (volatile unsigned char *)addr;
    p[0] = (unsigned char)((value >> 24) & 0xFFU);
    p[1] = (unsigned char)((value >> 16) & 0xFFU);
    p[2] = (unsigned char)((value >> 8)  & 0xFFU);
    p[3] = (unsigned char)(value & 0xFFU);
}

static int Q9M_PrsNamIsNameChar(unsigned char c);
static Q9_u16 Q9M_NativeValidatePathname(Q9_u32 pathnamePtr,
                                         Q9_u32 *outPastName);
Q9_u32 Q9M_ProcPathDesc(Q9_u16 pathNum, Q9_u16 *outError);

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_PathNameFold
// Description:  Upper case to lower case.
// Parameter:    unsigned char c                  character
// Return:       unsigned char                    folded character
//-------------------------------------------------------------------------------------------------
static unsigned char Q9M_PathNameFold(unsigned char c)
{
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c - 'A' + 'a') : c;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_NativePathEquals
// Description:  Exact compare of a path with a zero-terminated string.
// Parameter:    Q9_u32 pathnamePtr               path
//               const char *expected             expected text
// Return:       int                              1 if equal
//-------------------------------------------------------------------------------------------------
static int Q9M_NativePathEquals(Q9_u32 pathnamePtr, const char *expected)
{
    const volatile Q9_u8 *p = (const volatile Q9_u8 *)pathnamePtr;
    Q9_u32 i = 0;

    if (pathnamePtr == 0 || expected == 0)
        return 0;
    while (expected[i] != 0) {
        if (p[i] != (Q9_u8)expected[i])
            return 0;
        i++;
    }
    return p[i] == 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_NativeClassifyPathname
// Description:  Validates the whole path and classifies it in the small native name space:
//               "/term" console, "/dd/SYS/motd" file; with the directory bit "/dd" and
//               "/dd/SYS" directories. Everything else is $DD (not found).
// Parameter:    Q9_u32 pathnamePtr               path
//               Q9_u32 mode                      access mode
//               Q9_u32 *outPastName              receives the address behind the name
//               Q9_u16 *outKind, *outObject      receive kind and object id
// Return:       Q9_u16                           0 or error number
//-------------------------------------------------------------------------------------------------
static Q9_u16 Q9M_NativeClassifyPathname(Q9_u32 pathnamePtr, Q9_u32 mode,
                                         Q9_u32 *outPastName,
                                         Q9_u16 *outKind,
                                         Q9_u16 *outObject)
{
    const volatile Q9_u8 *p;
    Q9_u32 i = 0;
    Q9_u32 firstLen = 0;
    Q9_u8 first[8];
    Q9_u16 err;

    if (outPastName)
        *outPastName = pathnamePtr;
    if (outKind)
        *outKind = Q9M_PATH_KIND_UNRESOLVED;
    if (outObject)
        *outObject = Q9M_NATIVE_OBJECT_NONE;
    if (pathnamePtr == 0)
        return Q9M_E_BPNAM;

    p = (const volatile Q9_u8 *)pathnamePtr;
    while (p[i] == '/')
        i++;
    while (firstLen < sizeof(first) &&
           Q9M_PrsNamIsNameChar((unsigned char)(p[i] & 0x7fU))) {
        first[firstLen++] = Q9M_PathNameFold((unsigned char)(p[i] & 0x7fU));
        i++;
        if (p[i - 1] & 0x80U)
            break;
    }

    // The same validator as Q$Open, so both agree on empty or doubled components.
    err = Q9M_NativeValidatePathname(pathnamePtr, outPastName);
    if (err != 0)
        return err;

    if ((mode & 0x80UL) != 0) {
        if (Q9M_NativePathEquals(pathnamePtr, "/dd")) {
            *outKind = Q9M_PATH_KIND_DIRECTORY;
            *outObject = Q9M_NATIVE_OBJECT_DD;
            return 0;
        }
        if (Q9M_NativePathEquals(pathnamePtr, "/dd/SYS")) {
            *outKind = Q9M_PATH_KIND_DIRECTORY;
            *outObject = Q9M_NATIVE_OBJECT_SYS;
            return 0;
        }
        return Q9M_E_MNF;
    }
    if (Q9M_NativePathEquals(pathnamePtr, "/term")) {
        *outKind = Q9M_PATH_KIND_CONSOLE;
        *outObject = Q9M_NATIVE_OBJECT_TERM;
        return 0;
    }
    if (Q9M_NativePathEquals(pathnamePtr, "/dd/SYS/motd")) {
        *outKind = Q9M_PATH_KIND_FILESYSTEM;
        *outObject = Q9M_NATIVE_OBJECT_MOTD;
        return 0;
    }
    return Q9M_E_MNF;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcAllPD
// Description:  Q$AllPD (callcode $30): allocates a descriptor and enters it into a descriptor
//               block table. Table: +$00 highest valid index (word), +$02 word set by the
//               I/O manager, +idx*4 descriptor pointer (0 = free). Index 0 is the table head and
//               never used. The descriptor gets its own number at offset 0 (the I/O manager
//               checks it). Out: A1 descriptor, D0.w number.
// Parameter:    Q9_u32 dbtAddr                   table (A0)
//               Q9_u32 *outDesc, Q9_u16 *outNum  receive descriptor and number
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcAllPD(Q9_u32 dbtAddr, Q9_u32 *outDesc, Q9_u16 *outNum, Q9_u16 *outError)
{
    Q9_u16 maxIndex;
    Q9_u32 idx;
    Q9_u32 desc;
    Q9_u32 i;

    *outDesc  = 0;
    *outNum   = 0;
    *outError = 0;

    if (dbtAddr == 0) {
        *outError = 0x00D2U;            // $D2 (bad address)
        return 0;
    }

    maxIndex = Q9M_ReadU16BE(dbtAddr);

    for (idx = 1; idx <= (Q9_u32)maxIndex; idx++) {
        if (Q9M_ReadU32BE_At(dbtAddr + idx * 4UL) == 0)
            break;
    }

    if (idx > (Q9_u32)maxIndex) {
        *outError = 0x00C8U;            // $C8 (table full)
        return 0;
    }

    desc = Q9M_PathPoolAlloc();
    if (desc == 0) {
        *outError = 0x00C8U;            // pool used up: same case for the caller
        return 0;
    }

    for (i = 0; i < Q9M_PATHDESC_SIZE; i++)
        *(volatile unsigned char *)(desc + i) = 0;

    Q9M_WriteU16BE(desc, (Q9_u16)idx);
    Q9M_WriteU32BE_At(dbtAddr + idx * 4UL, desc);

    *outDesc = desc;
    *outNum  = (Q9_u16)idx;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcRetPD
// Description:  Q$RetPD (callcode $31): returns a descriptor from the table to the pool. The
//               number stored in the descriptor must match, so a stale table entry cannot free
//               an unrelated pool object.
// Parameter:    Q9_u32 dbtAddr                   table (A0)
//               Q9_u16 num                       number (D0.w)
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcRetPD(Q9_u32 dbtAddr, Q9_u16 num, Q9_u16 *outError)
{
    Q9_u16 maxIndex;
    Q9_u32 desc;

    *outError = 0;

    if (dbtAddr == 0) {
        *outError = 0x00D2U;            // $D2 (bad address)
        return 0;
    }

    maxIndex = Q9M_ReadU16BE(dbtAddr);
    if (num == 0 || (Q9_u32)num > (Q9_u32)maxIndex) {
        *outError = 0x00C9U;            // $C9 (bad path number)
        return 0;
    }

    desc = Q9M_ReadU32BE_At(dbtAddr + (Q9_u32)num * 4UL);
    if (desc == 0) {
        *outError = 0x00C9U;            // already free
        return 0;
    }

#ifndef Q9M_TEST_PATHPOOL_FREE_HOOK
    if (Q9M_ReadU16BE(desc + Q9M_PATHDESC_NUM_OFF) != num) {
        *outError = 0x00C9U;            // inconsistent slot
        return 0;
    }
#endif

    Q9M_WriteU32BE_At(dbtAddr + (Q9_u32)num * 4UL, 0);
    Q9M_PathPoolFree(desc);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_PrsNamIsNameChar
// Description:  Name character: letters, digits, '_', '.', '$'.
// Parameter:    unsigned char c                  character
// Return:       int                              1 if a name character
//-------------------------------------------------------------------------------------------------
static int Q9M_PrsNamIsNameChar(unsigned char c)
{
    if (c >= 'A' && c <= 'Z') return 1;
    if (c >= 'a' && c <= 'z') return 1;
    if (c >= '0' && c <= '9') return 1;
    return (c == '_' || c == '.' || c == '$');
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcPrsNam
// Description:  Q$PrsNam (callcode $10): parses one element of a path list. Leading '/' are
//               skipped. A component may end with bit 7 set on its last character. The
//               directory search of a file manager calls it once per level and needs both
//               pointers: A0 = start of the name (compare pointer for Q$CmpNam) and A1 = behind
//               the last name character, on the delimiter itself (the caller skips the delimiter
//               on its next call).
// Parameter:    Q9_u32 pathPtr                   path (A0)
//               Q9_u32 *outNameStart             receives A1 (behind the name)
//               Q9_u32 *outPastName              receives A0 (start of the name)
//               Q9_u16 *outLen                   receives the length (D1.w)
//               Q9_u16 *outDelim                 receives the delimiter (D0.b)
//               Q9_u16 *outError                 receives $D7 for an empty name
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcPrsNam(Q9_u32 pathPtr, Q9_u32 *outNameStart, Q9_u32 *outPastName,
                   Q9_u16 *outLen, Q9_u16 *outDelim, Q9_u16 *outError)
{
    const volatile unsigned char *p;
    Q9_u32 i = 0;
    Q9_u32 start;

    *outNameStart = 0;
    *outPastName  = pathPtr;
    *outLen       = 0;
    *outDelim     = 0;
    *outError     = 0;

    if (pathPtr == 0) {
        *outError = 0x00D7U;            // $D7 (bad path name)
        return 0;
    }

    p = (const volatile unsigned char *)pathPtr;

    while (p[i] == '/')                  // skip leading delimiters
        i++;

    start = i;
    while (Q9M_PrsNamIsNameChar((unsigned char)(p[i] & 0x7fU))) {
        unsigned char c = p[i++];
        if (c & 0x80U)
            break;
    }

    if (i == start) {                    // empty name
        *outError = 0x00D7U;
        return 0;
    }

    *outNameStart = pathPtr + i;
    *outLen       = (Q9_u16)(i - start);
    *outDelim     = (p[i - 1] & 0x80U) ? 0U : (Q9_u16)p[i];

    *outPastName = pathPtr + start;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_NativeValidatePathname
// Description:  Checks the path syntax: optional leading '/', non-empty components of name
//               characters, zero end within 256 bytes.
// Parameter:    Q9_u32 pathnamePtr               path
//               Q9_u32 *outPastName              receives the address behind the end byte
// Return:       Q9_u16                           0 or $D7 (bad path name)
//-------------------------------------------------------------------------------------------------
static Q9_u16 Q9M_NativeValidatePathname(Q9_u32 pathnamePtr, Q9_u32 *outPastName)
{
    const volatile Q9_u8 *p;
    Q9_u32 i = 0;
    Q9_u32 sawName = 0;
    Q9_u32 componentLen = 0;

    if (pathnamePtr == 0)
        return Q9M_E_BPNAM;
    p = (const volatile Q9_u8 *)pathnamePtr;
    while (i < 256UL) {
        Q9_u8 c = p[i++];
        if (c == 0) {
            if (componentLen == 0 || sawName == 0)
                return Q9M_E_BPNAM;
            if (outPastName)
                *outPastName = pathnamePtr + i;
            return 0;
        }
        if (c == '/') {
            if (componentLen == 0) {
                if (i == 1 && sawName == 0)
                    continue; // root of an absolute path
                return Q9M_E_BPNAM;
            }
            componentLen = 0;
            continue;
        }
        if (!Q9M_PrsNamIsNameChar((unsigned char)(c & 0x7fU)))
            return Q9M_E_BPNAM;
        componentLen++;
        sawName = 1;
    }
    return Q9M_E_BPNAM; // not terminated or too long
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcIOpen
// Description:  Native Q$Open: classifies the path, allocates a descriptor and enters it into
//               the lowest free path table slot (from 3) of the current process. The global
//               descriptor number and the process-local path number are kept apart. Mode 0
//               becomes read+write (a path without any access would be useless).
// Parameter:    Q9_u32 mode                      access mode (D0.b)
//               Q9_u32 pathnamePtr               path (A0)
//               Q9_u32 *outPastName              receives the address behind the name
//               Q9_u16 *outError                 receives the error number
// Return:       Q9_u32                           path number, 0 on failure
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcIOpen(Q9_u32 mode, Q9_u32 pathnamePtr, Q9_u32 *outPastName,
                     Q9_u16 *outError)
{
    Q9_u32 slot;
    Q9_u32 pathNum;
    Q9_u32 descriptorNum;
    Q9_u32 procDesc;
    Q9_u32 pathIndex;
    Q9_u16 pathKind;
    Q9_u16 pathObject;

    *outError = 0;
    *outPastName = pathnamePtr;

    if ((mode & ~0xD7UL) != 0) {
        *outError = Q9M_E_BMODE;
        return 0;
    }
    *outError = Q9M_NativeClassifyPathname(pathnamePtr, mode, outPastName,
                                           &pathKind, &pathObject);
    if (*outError != 0)
        return 0;
    slot = Q9M_PathPoolAlloc();
    if (slot == 0) {
        *outError = Q9M_E_PTHFUL;
        return 0;
    }

    descriptorNum = (slot - Q9M_GetU32(Q9M_PATHPOOL_BASE_ADDR)) / Q9M_PATHDESC_SIZE + 3UL;
    pathNum = descriptorNum;
    procDesc = Q9M_GetU32(Q9_D_PROC);
    if (procDesc != 0) {
        pathNum = 0;
        for (pathIndex = 3; pathIndex < Q9M_PROCDESC_PATH_COUNT; pathIndex++) {
            if (Q9M_ReadU16BE(procDesc + Q9M_PROCDESC_PATH_OFF + pathIndex * 2UL) == 0) {
                pathNum = pathIndex;
                break;
            }
        }
        if (pathNum == 0) {
            Q9M_PathPoolFree(slot);
            *outError = Q9M_E_PTHFUL;
            return 0;
        }
    }

    Q9M_WriteU16BE(slot + Q9M_PATHDESC_NUM_OFF, (Q9_u16)descriptorNum);
    Q9M_WriteU16BE(slot + Q9M_PATHDESC_KIND_OFF, pathKind);
    Q9M_WriteU16BE(slot + Q9M_PATHDESC_OBJECT_OFF, pathObject);
    Q9M_WriteU16BE(slot + Q9M_PATHDESC_REF_OFF, 1);
    Q9M_WriteU32BE_At(slot + Q9M_PATHDESC_POS_OFF, 0);

    // The process table is the authoritative lookup for the I/O manager and the native handlers.
    if (procDesc != 0)
        Q9M_WriteU16BE(procDesc + Q9M_PROCDESC_PATH_OFF + pathNum * 2UL,
                       (Q9_u16)descriptorNum);

    {
        Q9_u8 m = (Q9_u8)(mode & 0xFFUL);
        if (m == 0)
            m = 3;                      // read | write
        *(volatile Q9_u8 *)(slot + Q9M_PATHDESC_MODE_OFF) = m;
    }

    return pathNum;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcPathDesc
// Description:  Resolves a process-local path number to the native descriptor. Every native
//               I/O operation goes through here; the repeated descriptor number is checked, so
//               a stale path table entry cannot hit another object.
// Parameter:    Q9_u16 pathNum                   path number
//               Q9_u16 *outError                 receives the error number (may be 0)
// Return:       Q9_u32                           descriptor, 0 on failure
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_ProcPathDesc(Q9_u16 pathNum, Q9_u16 *outError)
{
    Q9_u32 procDesc;
    Q9_u16 descriptorNum;
    Q9_u32 pathDesc;
    Q9_u32 poolBase;

    if (outError)
        *outError = 0;
    if (pathNum < 3 || pathNum >= Q9M_PROCDESC_PATH_COUNT) {
        if (outError)
            *outError = Q9M_E_BPNUM;
        return 0;
    }

    procDesc = Q9M_GetU32(Q9_D_PROC);
    if (procDesc == 0) {
        if (outError)
            *outError = Q9M_E_BPNUM;
        return 0;
    }
    descriptorNum = Q9M_ReadU16BE(procDesc + Q9M_PROCDESC_PATH_OFF +
                                   (Q9_u32)pathNum * 2UL);
    if (descriptorNum < 3) {
        if (outError)
            *outError = Q9M_E_BPNUM;
        return 0;
    }

    poolBase = Q9M_GetU32(Q9M_PATHPOOL_BASE_ADDR);
    if (poolBase == 0) {
        if (outError)
            *outError = Q9M_E_BPNUM;
        return 0;
    }
    pathDesc = poolBase + ((Q9_u32)descriptorNum - 3UL) * Q9M_PATHDESC_SIZE;
    if (Q9M_ReadU16BE(pathDesc + Q9M_PATHDESC_NUM_OFF) != descriptorNum) {
        if (outError)
            *outError = Q9M_E_BPNUM;
        return 0;
    }
    return pathDesc;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcPathState
// Description:  Reads kind, mode, references and position of a path (the single reader of the
//               descriptor layout).
// Parameter:    Q9_u16 pathNum                   path number
//               out pointers                     receive the fields (each may be 0)
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcPathState(Q9_u16 pathNum, Q9_u16 *outKind, Q9_u8 *outMode,
                      Q9_u16 *outRefs, Q9_u32 *outPosition,
                      Q9_u16 *outError)
{
    Q9_u32 pathDesc;
    Q9_u16 err = 0;

    pathDesc = Q9M_ProcPathDesc(pathNum, &err);
    if (pathDesc == 0) {
        if (outError)
            *outError = err;
        return 0;
    }
    if (outKind)
        *outKind = Q9M_ReadU16BE(pathDesc + Q9M_PATHDESC_KIND_OFF);
    if (outMode)
        *outMode = *(volatile Q9_u8 *)(pathDesc + Q9M_PATHDESC_MODE_OFF);
    if (outRefs)
        *outRefs = Q9M_ReadU16BE(pathDesc + Q9M_PATHDESC_REF_OFF);
    if (outPosition)
        *outPosition = Q9M_ReadU32BE_At(pathDesc + Q9M_PATHDESC_POS_OFF);
    if (outError)
        *outError = 0;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcPathCheckAccess
// Description:  Checks the read/write bits of a request against the open mode; the other mode
//               bits are left to the operation itself.
// Parameter:    Q9_u16 pathNum                   path number
//               Q9_u8 requestedMode              requested bits
//               Q9_u16 *outError                 receives the error number (may be 0)
// Return:       int                              1 if allowed
//-------------------------------------------------------------------------------------------------
int Q9M_ProcPathCheckAccess(Q9_u16 pathNum, Q9_u8 requestedMode,
                            Q9_u16 *outError)
{
    Q9_u32 pathDesc;
    Q9_u8 grantedMode;
    Q9_u16 err = 0;

    pathDesc = Q9M_ProcPathDesc(pathNum, &err);
    if (pathDesc == 0) {
        if (outError)
            *outError = err;
        return 0;
    }
    grantedMode = *(volatile Q9_u8 *)(pathDesc + Q9M_PATHDESC_MODE_OFF);
    if ((requestedMode & 0x03U) != 0 &&
        (grantedMode & (requestedMode & 0x03U)) !=
            (requestedMode & 0x03U)) {
        if (outError)
            *outError = Q9M_E_BMODE;
        return 0;
    }
    if (outError)
        *outError = 0;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcPathSupports
// Description:  Whether a native backend exists for an operation: close always; the console
//               for read..seek; the motd file for read.
// Parameter:    Q9_u16 pathNum                   path number
//               Q9_u8 operation                  Q9M_NATIVE_OP_*
//               Q9_u16 *outError                 receives $D0 if not supported (may be 0)
// Return:       int                              1 if supported
//-------------------------------------------------------------------------------------------------
int Q9M_ProcPathSupports(Q9_u16 pathNum, Q9_u8 operation,
                         Q9_u16 *outError)
{
    Q9_u16 kind = Q9M_PATH_KIND_UNRESOLVED;
    Q9_u16 object = Q9M_NATIVE_OBJECT_NONE;
    Q9_u32 pathDesc;
    Q9_u16 err = 0;

    pathDesc = Q9M_ProcPathDesc(pathNum, &err);
    if (pathDesc == 0) {
        if (outError)
            *outError = err;
        return 0;
    }
    kind = Q9M_ReadU16BE(pathDesc + Q9M_PATHDESC_KIND_OFF);
    object = Q9M_ReadU16BE(pathDesc + Q9M_PATHDESC_OBJECT_OFF);
    if (operation == Q9M_NATIVE_OP_CLOSE ||
        (kind == Q9M_PATH_KIND_CONSOLE && operation >= Q9M_NATIVE_OP_READ &&
         operation <= Q9M_NATIVE_OP_SEEK) ||
        (kind == Q9M_PATH_KIND_FILESYSTEM &&
         object == Q9M_NATIVE_OBJECT_MOTD &&
         operation == Q9M_NATIVE_OP_READ)) {
        if (outError)
            *outError = 0;
        return 1;
    }
    if (outError)
        *outError = Q9M_E_UNKSVC;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcNativeClose
// Description:  Closes a process-local native path: the path table entry is cleared at once,
//               the reference count goes down, the descriptor returns to the pool with the last
//               reference.
// Parameter:    Q9_u16 pathNum                   path number
//               Q9_u16 *outError                 receives the error number (may be 0)
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcNativeClose(Q9_u16 pathNum, Q9_u16 *outError)
{
    Q9_u32 procDesc;
    Q9_u32 pathDesc;
    Q9_u32 pathEntry;
    Q9_u16 descriptorNum;
    Q9_u16 refs;
    Q9_u16 err = 0;

    pathDesc = Q9M_ProcPathDesc(pathNum, &err);
    if (pathDesc == 0) {
        if (outError)
            *outError = err;
        return 0;
    }
    procDesc = Q9M_GetU32(Q9_D_PROC);
    if (procDesc == 0) {
        if (outError)
            *outError = Q9M_E_BPNUM;
        return 0;
    }

    descriptorNum = Q9M_ReadU16BE(pathDesc + Q9M_PATHDESC_NUM_OFF);
    refs = Q9M_ReadU16BE(pathDesc + Q9M_PATHDESC_REF_OFF);
    if (descriptorNum < 3 || refs == 0) {
        if (outError)
            *outError = Q9M_E_BPNUM;
        return 0;
    }

    pathEntry = procDesc + Q9M_PROCDESC_PATH_OFF +
                (Q9_u32)pathNum * 2UL;
    Q9M_WriteU16BE(pathEntry, 0);
    refs--;
    Q9M_WriteU16BE(pathDesc + Q9M_PATHDESC_REF_OFF, refs);
    if (refs == 0) {
        Q9M_SetU32(pathDesc, Q9M_GetU32(Q9M_PATHPOOL_FREE_ADDR));
        Q9M_SetU32(Q9M_PATHPOOL_FREE_ADDR, pathDesc);
    }
    if (outError)
        *outError = 0;
    return 1;
}

int Q9M_ProcNativeRead(Q9_u16 pathNum, Q9_u32 bufferPtr, Q9_u32 count,
                       Q9_u32 *outCount, Q9_u16 *outError);

#ifndef Q9M_NATIVE_READ_SCRATCH_PATH
#define Q9M_NATIVE_READ_SCRATCH_PATH  0x1F38UL
#define Q9M_NATIVE_READ_SCRATCH_BUF   0x1F3CUL
#define Q9M_NATIVE_READ_SCRATCH_COUNT 0x1F40UL
#define Q9M_NATIVE_READ_SCRATCH_DONE  0x1F44UL
#define Q9M_NATIVE_READ_SCRATCH_ERROR 0x1F48UL
#define Q9M_NATIVE_READ_SCRATCH_OK    0x1F4CUL
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysNativeReadImpl
// Description:  Bridge for the native Q$Read (the register interface stays in assembler, the
//               logic is host testable).
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysNativeReadImpl(void)
{
    Q9_u32 done = 0;
    Q9_u16 err = 0;

    if (Q9M_ProcNativeRead(
            (Q9_u16)Q9M_GetU32(Q9M_NATIVE_READ_SCRATCH_PATH),
            Q9M_GetU32(Q9M_NATIVE_READ_SCRATCH_BUF),
            Q9M_GetU32(Q9M_NATIVE_READ_SCRATCH_COUNT),
            &done, &err)) {
        Q9M_SetU32(Q9M_NATIVE_READ_SCRATCH_DONE, done);
        Q9M_SetU32(Q9M_NATIVE_READ_SCRATCH_ERROR, 0UL);
        Q9M_SetU32(Q9M_NATIVE_READ_SCRATCH_OK, 1UL);
    } else {
        Q9M_SetU32(Q9M_NATIVE_READ_SCRATCH_DONE, 0UL);
        Q9M_SetU32(Q9M_NATIVE_READ_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_NATIVE_READ_SCRATCH_OK, 0UL);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcNativeRead
// Description:  Minimal read-only file backend (one fixed text file) with position-aware reads.
// Parameter:    Q9_u16 pathNum                   path number
//               Q9_u32 bufferPtr, count          target buffer and byte count
//               Q9_u32 *outCount                 receives the bytes read (may be 0)
//               Q9_u16 *outError                 receives the error number (may be 0)
// Return:       int                              1 on success (0 bytes at the end), 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcNativeRead(Q9_u16 pathNum, Q9_u32 bufferPtr, Q9_u32 count,
                       Q9_u32 *outCount, Q9_u16 *outError)
{
    static const Q9_u8 motd[] = "Q9 native I/O\r\n";
    Q9_u32 pathDesc;
    Q9_u32 position;
    Q9_u32 available;
    Q9_u32 amount;
    Q9_u16 kind;
    Q9_u16 object;
    Q9_u8 mode;
    Q9_u16 refs;
    Q9_u16 err = 0;
    Q9_u32 i;

    if (outCount)
        *outCount = 0;
    pathDesc = Q9M_ProcPathDesc(pathNum, &err);
    if (pathDesc == 0) {
        if (outError)
            *outError = err;
        return 0;
    }
    kind = Q9M_ReadU16BE(pathDesc + Q9M_PATHDESC_KIND_OFF);
    object = Q9M_ReadU16BE(pathDesc + Q9M_PATHDESC_OBJECT_OFF);
    mode = *(volatile Q9_u8 *)(pathDesc + Q9M_PATHDESC_MODE_OFF);
    refs = Q9M_ReadU16BE(pathDesc + Q9M_PATHDESC_REF_OFF);
    position = Q9M_ReadU32BE_At(pathDesc + Q9M_PATHDESC_POS_OFF);
    (void)refs;
    if ((mode & 0x01U) == 0) {
        if (outError)
            *outError = Q9M_E_BMODE;
        return 0;
    }
    if (kind != Q9M_PATH_KIND_FILESYSTEM ||
        object != Q9M_NATIVE_OBJECT_MOTD) {
        if (outError)
            *outError = Q9M_E_UNKSVC;
        return 0;
    }
    if (bufferPtr == 0 && count != 0) {
        if (outError)
            *outError = 0x00D2U;
        return 0;
    }
    if (position >= (Q9_u32)(sizeof(motd) - 1U)) {
        if (outError)
            *outError = 0;
        return 1;
    }
    available = (Q9_u32)(sizeof(motd) - 1U) - position;
    amount = count < available ? count : available;
    for (i = 0; i < amount; i++)
        *(volatile Q9_u8 *)(bufferPtr + i) = motd[position + i];
    Q9M_WriteU32BE_At(pathDesc + Q9M_PATHDESC_POS_OFF, position + amount);
    if (outCount)
        *outCount = amount;
    if (outError)
        *outError = 0;
    return 1;
}

// Q$AllPD scratch cells (after Q9M_TrapA4Save $13A8, before the Q$SSvc marker table); a host
// test redirects them to real buffers.
#ifndef Q9M_ALLPD_SCRATCH_DBTIN
#define Q9M_ALLPD_SCRATCH_DBTIN   0x13ACUL   // Q9_u32: A0 in = table
#endif
#ifndef Q9M_ALLPD_SCRATCH_DESC
#define Q9M_ALLPD_SCRATCH_DESC    0x13B0UL   // Q9_u32: A1 out = descriptor
#endif
#ifndef Q9M_ALLPD_SCRATCH_NUM
#define Q9M_ALLPD_SCRATCH_NUM     0x13B4UL   // Q9_u32: D0.w out = number
#endif
#ifndef Q9M_ALLPD_SCRATCH_ERROR
#define Q9M_ALLPD_SCRATCH_ERROR   0x13B8UL   // Q9_u32: D1.w out on error
#endif
#ifndef Q9M_ALLPD_SCRATCH_SUCCESS
#define Q9M_ALLPD_SCRATCH_SUCCESS 0x13BCUL   // Q9_u32: 0 = failure / 1 = success
#endif

// Q$Open scratch cells (after the Q$SSvc cells $134C..$1354).
#ifndef Q9M_IOpenScratch_Mode
#define Q9M_IOpenScratch_Mode     0x1360UL   // Q9_u32: D0.b in (low byte used)
#endif
#ifndef Q9M_IOpenScratch_NamePtr
#define Q9M_IOpenScratch_NamePtr  0x1364UL   // Q9_u32: A0 in
#endif
#ifndef Q9M_IOpenScratch_PastName
#define Q9M_IOpenScratch_PastName 0x1368UL   // Q9_u32: A0 out
#endif
#ifndef Q9M_IOpenScratch_PathNum
#define Q9M_IOpenScratch_PathNum  0x136CUL   // Q9_u32: D0.w out (0 = failure)
#endif
#ifndef Q9M_IOpenScratch_Error
#define Q9M_IOpenScratch_Error    0x1374UL   // Q9_u32: D1.w out on error ($1370 is the dispatcher's callcode word)
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysAllPDImpl
// Description:  Bridge for Q$AllPD.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysAllPDImpl(void)
{
    Q9_u32 dbt  = Q9M_GetU32(Q9M_ALLPD_SCRATCH_DBTIN);
    Q9_u32 desc = 0;
    Q9_u16 num  = 0;
    Q9_u16 err  = 0;

    if (Q9M_ProcAllPD(dbt, &desc, &num, &err)) {
        Q9M_SetU32(Q9M_ALLPD_SCRATCH_DESC, desc);
        Q9M_SetU32(Q9M_ALLPD_SCRATCH_NUM, (Q9_u32)num);
        Q9M_SetU32(Q9M_ALLPD_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_ALLPD_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_ALLPD_SCRATCH_SUCCESS, 0UL);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysRetPDImpl
// Description:  Bridge for Q$RetPD.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysRetPDImpl(void)
{
    Q9_u16 err = 0;
    Q9_u32 dbt = Q9M_GetU32(Q9M_RETPD_SCRATCH_DBTIN);
    Q9_u16 num = (Q9_u16)Q9M_GetU32(Q9M_RETPD_SCRATCH_NUMIN);

    if (Q9M_ProcRetPD(dbt, num, &err)) {
        Q9M_SetU32(Q9M_RETPD_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_RETPD_SCRATCH_SUCCESS, 0UL);
    }
    Q9M_SetU32(Q9M_RETPD_SCRATCH_ERROR, (Q9_u32)err);
}

// Q$PrsNam scratch cells.
#ifndef Q9M_PRSNAM_SCRATCH_PATH
#define Q9M_PRSNAM_SCRATCH_PATH   0x13ECUL   // Q9_u32: A0 in = path
#define Q9M_PRSNAM_SCRATCH_NAME   0x13F0UL   // Q9_u32: A1 out = behind the last name character
#define Q9M_PRSNAM_SCRATCH_PAST   0x13F4UL   // Q9_u32: A0 out = start of the name
#define Q9M_PRSNAM_SCRATCH_LEN    0x13F8UL   // Q9_u32: D1.w out = length
#define Q9M_PRSNAM_SCRATCH_DELIM  0x13FCUL   // Q9_u32: D0.b out = delimiter
#define Q9M_PRSNAM_SCRATCH_ERROR  0x1600UL   // Q9_u32: D1.w out on error
#define Q9M_PRSNAM_SCRATCH_OK     0x1604UL   // Q9_u32: 0 = failure / 1 = success
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysPrsNamImpl
// Description:  Bridge for Q$PrsNam.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysPrsNamImpl(void)
{
    Q9_u32 nameStart = 0, pastName = 0;
    Q9_u16 len = 0, delim = 0, err = 0;

    if (Q9M_ProcPrsNam(Q9M_GetU32(Q9M_PRSNAM_SCRATCH_PATH),
                       &nameStart, &pastName, &len, &delim, &err)) {
        Q9M_SetU32(Q9M_PRSNAM_SCRATCH_NAME, nameStart);
        Q9M_SetU32(Q9M_PRSNAM_SCRATCH_PAST, pastName);
        Q9M_SetU32(Q9M_PRSNAM_SCRATCH_LEN, (Q9_u32)len);
        Q9M_SetU32(Q9M_PRSNAM_SCRATCH_DELIM, (Q9_u32)delim);
        Q9M_SetU32(Q9M_PRSNAM_SCRATCH_OK, 1UL);
    } else {
        Q9M_SetU32(Q9M_PRSNAM_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_PRSNAM_SCRATCH_OK, 0UL);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysIOpenImpl
// Description:  Bridge for the native Q$Open. A new path is resolved once more through
//               Q9M_ProcPathDesc: Q$Open must never report a path that the common lookup
//               cannot resolve.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysIOpenImpl(void)
{
    Q9_u32 mode     = Q9M_GetU32(Q9M_IOpenScratch_Mode);
    Q9_u32 namePtr  = Q9M_GetU32(Q9M_IOpenScratch_NamePtr);
    Q9_u32 pastName = 0;
    Q9_u32 pathNum;
    Q9_u32 pathDesc;
    Q9_u16 err = 0;
    Q9_u16 resolveErr = 0;

    pathNum = Q9M_ProcIOpen(mode, namePtr, &pastName, &err);
    if (pathNum != 0) {
        pathDesc = Q9M_ProcPathDesc((Q9_u16)pathNum, &resolveErr);
        if (pathDesc == 0) {
            pathNum = 0;
            err = resolveErr;
        }
    }

    Q9M_SetU32(Q9M_IOpenScratch_PastName, pastName);
    Q9M_SetU32(Q9M_IOpenScratch_PathNum, pathNum);
    Q9M_SetU32(Q9M_IOpenScratch_Error, (Q9_u32)err);
}

#define Q9M_E_DIFFER 0x00A5U // names differ

// Q$FindPD scratch cells (after the Q$DelPrc block $1960..$1968, q9m68k_firstproc.c).
#ifndef Q9M_FINDPD_SCRATCH_NUM
#define Q9M_FINDPD_SCRATCH_NUM     0x1970UL // Q9_u32: D0.w in
#define Q9M_FINDPD_SCRATCH_DBT     0x1974UL // Q9_u32: A0 in
#define Q9M_FINDPD_SCRATCH_DESC    0x1978UL // Q9_u32: A1 out
#define Q9M_FINDPD_SCRATCH_ERROR   0x197CUL // Q9_u32: D1.w out on error
#define Q9M_FINDPD_SCRATCH_SUCCESS 0x1980UL // Q9_u32: 0/1
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_CmpNamFold
// Description:  Upper case to lower case.
// Parameter:    unsigned char c                  character
// Return:       unsigned char                    folded character
//-------------------------------------------------------------------------------------------------
static unsigned char Q9M_CmpNamFold(unsigned char c)
{
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c - 'A' + 'a') : c;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcCmpNam
// Description:  Q$CmpNam (callcode $11): compares a pattern of given length (not terminated, as
//               delivered by Q$PrsNam) with a zero-terminated name, ignoring case. '?' matches
//               one character, '*' any string. Iterative with one fallback point (constant
//               memory), so a stack overflow error ($A6) never occurs.
// Parameter:    Q9_u32 patternPtr                pattern (A0)
//               Q9_u16 patternLen                pattern length (D1.w)
//               Q9_u32 targetPtr                 name (A1)
//               Q9_u16 *outError                 receives $A5 if different
// Return:       int                              1 if equal
//-------------------------------------------------------------------------------------------------
int Q9M_ProcCmpNam(Q9_u32 patternPtr, Q9_u16 patternLen, Q9_u32 targetPtr,
                   Q9_u16 *outError)
{
    const volatile unsigned char *pat;
    const volatile unsigned char *tgt;
    Q9_u32 pi = 0, ti = 0;
    Q9_u32 starPat = 0, starTgt = 0;
    int haveStar = 0;

    *outError = 0;

    if (patternPtr == 0 || targetPtr == 0) {
        *outError = Q9M_E_DIFFER;
        return 0;
    }

    pat = (const volatile unsigned char *)patternPtr;
    tgt = (const volatile unsigned char *)targetPtr;

    while (tgt[ti] != 0) {
        if (pi < (Q9_u32)patternLen && pat[pi] == '*') {
            // remember the fallback point, consume nothing yet
            haveStar = 1;
            starPat  = pi;
            starTgt  = ti;
            pi++;
        } else if (pi < (Q9_u32)patternLen &&
                   (pat[pi] == '?' ||
                    Q9M_CmpNamFold(pat[pi]) == Q9M_CmpNamFold(tgt[ti]))) {
            pi++;
            ti++;
        } else if (haveStar) {
            // let the last '*' take one more character
            starTgt++;
            ti = starTgt;
            pi = starPat + 1;
        } else {
            *outError = Q9M_E_DIFFER;
            return 0;
        }
    }

    // The name is used up: the rest of the pattern may only be '*'.
    while (pi < (Q9_u32)patternLen && pat[pi] == '*') {
        pi++;
    }

    if (pi != (Q9_u32)patternLen) {
        *outError = Q9M_E_DIFFER;
        return 0;
    }
    return 1;
}

// Q$CmpNam scratch cells (after the Q$SPrior block $18A0..$18AC, q9m68k_procapi.c).
#ifndef Q9M_CMPNAM_SCRATCH_PATTERN
#define Q9M_CMPNAM_SCRATCH_PATTERN 0x18B0UL // Q9_u32: A0 in = pattern
#define Q9M_CMPNAM_SCRATCH_TARGET  0x18B4UL // Q9_u32: A1 in = name
#define Q9M_CMPNAM_SCRATCH_PATLEN  0x18B8UL // Q9_u32: D1.w in = pattern length
#define Q9M_CMPNAM_SCRATCH_ERROR   0x18BCUL // Q9_u32: D1.w out on error
#define Q9M_CMPNAM_SCRATCH_SUCCESS 0x18C0UL // Q9_u32: 0 = different / 1 = equal
#endif

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysCmpNamImpl
// Description:  Bridge for Q$CmpNam.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysCmpNamImpl(void)
{
    Q9_u16 err = 0;

    if (Q9M_ProcCmpNam(Q9M_GetU32(Q9M_CMPNAM_SCRATCH_PATTERN),
                       (Q9_u16)Q9M_GetU32(Q9M_CMPNAM_SCRATCH_PATLEN),
                       Q9M_GetU32(Q9M_CMPNAM_SCRATCH_TARGET),
                       &err)) {
        Q9M_SetU32(Q9M_CMPNAM_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_CMPNAM_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_CMPNAM_SCRATCH_SUCCESS, 0UL);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcFindPD
// Description:  Q$FindPD (callcode $2F): number to descriptor address, using the same table as
//               Q$AllPD/Q$RetPD (number 0 is the table head and invalid).
// Parameter:    Q9_u32 dbtAddr                   table (A0)
//               Q9_u16 num                       number (D0.w)
//               Q9_u32 *outDesc                  receives the descriptor (A1)
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcFindPD(Q9_u32 dbtAddr, Q9_u16 num, Q9_u32 *outDesc, Q9_u16 *outError)
{
    Q9_u16 maxIndex;
    Q9_u32 desc;

    *outDesc  = 0;
    *outError = 0;

    if (dbtAddr == 0) {
        *outError = 0x00D2U;            // $D2 (bad address)
        return 0;
    }

    maxIndex = Q9M_ReadU16BE(dbtAddr);

    if (num == 0 || (Q9_u32)num > (Q9_u32)maxIndex) {
        *outError = 0x00C9U;            // $C9 (bad path number)
        return 0;
    }

    desc = Q9M_ReadU32BE_At(dbtAddr + (Q9_u32)num * 4UL);
    if (desc == 0) {
        *outError = 0x00C9U;            // valid number, but not allocated
        return 0;
    }

    *outDesc = desc;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysFindPDImpl
// Description:  Bridge for Q$FindPD.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysFindPDImpl(void)
{
    Q9_u32 desc = 0;
    Q9_u16 err = 0;

    if (Q9M_ProcFindPD(Q9M_GetU32(Q9M_FINDPD_SCRATCH_DBT),
                       (Q9_u16)Q9M_GetU32(Q9M_FINDPD_SCRATCH_NUM),
                       &desc, &err)) {
        Q9M_SetU32(Q9M_FINDPD_SCRATCH_DESC, desc);
        Q9M_SetU32(Q9M_FINDPD_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_FINDPD_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_FINDPD_SCRATCH_SUCCESS, 0UL);
    }
}
