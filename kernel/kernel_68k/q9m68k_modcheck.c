//-------------------------------------------------------------------------------------------------
// File:         q9m68k_modcheck.c
//
// Description:  Validation of 68k module candidates: sync word and header parity. The header
//               parity is the XOR of the 24 big-endian words at $00..$2F and must be $FFFF.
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
// 26-12-06| 0.11| Delegate endian reads and header parity to kernel_common                 | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9m68k_config.h"
#include "q9k_endian.h"
#include "q9k_modcheck.h"

typedef unsigned short Q9_u16;
typedef unsigned long  Q9_u32;
typedef unsigned char  Q9_u8;

#define Q9_SYNC_68K     0x4AFCUL
#define Q9_HDRLEN_68K   0x30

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
    return (q9k_read_u16_be(addr) == Q9_SYNC_68K) ? 1 : 0;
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
    if (availableLen < Q9_HDRLEN_68K)
        return 0;

    if (!Q9M_CheckSyncWord(addr, availableLen))
        return 0;

    return q9k_header_parity_ok_be16(addr, Q9_HDRLEN_68K) ? 1 : 0;
}
