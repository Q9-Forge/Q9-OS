//-------------------------------------------------------------------------------------------------
// File:         q9m68k_modcheck.c
//
// Description:  Validation of 68k module candidates: sync word and header parity. The header
//               parity is the XOR of the 24 big-endian words at $00..$2F and must be $FFFF.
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

#include "q9m68k_config.h"

typedef unsigned short Q9_u16;
typedef unsigned long  Q9_u32;
typedef unsigned char  Q9_u8;

#define Q9_SYNC_68K     0x4AFCUL
#define Q9_HDRLEN_68K   0x30

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ReadU16BE
// Description:  Reads a big-endian word byte by byte (no alignment or byte order assumptions).
// Parameter:    const Q9_u8 *addr                address of the word
// Return:       Q9_u16                           value
//-------------------------------------------------------------------------------------------------
static Q9_u16 Q9M_ReadU16BE(const Q9_u8 *addr)
{
    return (Q9_u16)(((Q9_u16)addr[0] << 8) | addr[1]);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_CheckSyncWord
// Description:  Cheap first check for a scan over many candidate addresses: only the sync word,
//               no parity.
// Parameter:    const Q9_u8 *addr                candidate address
//               Q9_u32 availableLen              readable bytes from addr (at least 2)
// Return:       int                              1 if the sync word matches, else 0
//-------------------------------------------------------------------------------------------------
int Q9M_CheckSyncWord(const Q9_u8 *addr, Q9_u32 availableLen)
{
    if (addr == 0 || availableLen < 2)
        return 0;
    return (Q9M_ReadU16BE(addr) == Q9_SYNC_68K) ? 1 : 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ValidModuleHeader
// Description:  Full header check: sync word and header parity. Every read stays inside the
//               given length, because the caller scans untrusted memory at boot time.
// Parameter:    const Q9_u8 *addr                candidate address
//               Q9_u32 availableLen              readable bytes from addr (at least $30)
// Return:       int                              1 if valid, else 0
//-------------------------------------------------------------------------------------------------
int Q9M_ValidModuleHeader(const Q9_u8 *addr, Q9_u32 availableLen)
{
    Q9_u16 checksum;
    Q9_u32 i;

    if (availableLen < Q9_HDRLEN_68K)
        return 0;

    if (!Q9M_CheckSyncWord(addr, availableLen))
        return 0;

    checksum = 0;
    for (i = 0; i < Q9_HDRLEN_68K; i += 2)
        checksum ^= Q9M_ReadU16BE(addr + i);

    return (checksum == 0xFFFF) ? 1 : 0;
}
