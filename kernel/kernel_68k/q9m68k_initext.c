//-------------------------------------------------------------------------------------------------
// File:         q9m68k_initext.c
//
// Description:  Optional Q9 extension of the init module (number of CPUs, room for more). The
//               extension uses the header extension fields of the module header ($28 offset,
//               $2C size). An init module without it, or with an unknown one, gets the
//               defaults; the call never fails.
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
// Extension block (64 bytes, big endian): +0 magic "Q9IE", +4 version (word), +6 reserved,
// +8 CPU count (long), rest free for later fields. The size itself identifies the layout: a
// later version gets a different size. A full block would need a second extension.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

#define Q9M_HDREXT_OFF      0x28
#define Q9M_HDREXTSZ_OFF    0x2C

#define Q9M_INITEXT_SIZE    64
#define Q9M_INITEXT_MAGIC   0x51394945UL   // "Q9IE": Q9 init extension
#define Q9M_INITEXT_VERSION 1

#define Q9M_DEFAULT_CPU_COUNT 1             // no SMP unless the extension says so

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ReadU32BE / Q9M_ReadU16BE
// Description:  Read a big-endian long or word byte by byte.
// Parameter:    const Q9_u8 *p                   address of the value
// Return:       Q9_u32 / Q9_u16                  value
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_ReadU32BE(const Q9_u8 *p)
{
    return ((Q9_u32)p[0] << 24) | ((Q9_u32)p[1] << 16) |
           ((Q9_u32)p[2] << 8) | (Q9_u32)p[3];
}

static Q9_u16 Q9M_ReadU16BE(const Q9_u8 *p)
{
    return (Q9_u16)(((Q9_u16)p[0] << 8) | p[1]);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_GetCpuCount
// Description:  Number of CPUs from the init module extension. Every read is checked against
//               the readable length; anything unclear gives the default.
// Parameter:    const Q9_u8 *initModAddr         init module
//               Q9_u32 availableLen              readable bytes from initModAddr
// Return:       Q9_u32                           CPU count, at least 1
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_GetCpuCount(const Q9_u8 *initModAddr, Q9_u32 availableLen)
{
    Q9_u32 hdExtOffset;
    Q9_u16 hdExtSize;
    const Q9_u8 *ext;

    if (initModAddr == 0 || availableLen < Q9M_HDREXTSZ_OFF + 2)
        return Q9M_DEFAULT_CPU_COUNT;

    hdExtOffset = Q9M_ReadU32BE(initModAddr + Q9M_HDREXT_OFF);
    hdExtSize = Q9M_ReadU16BE(initModAddr + Q9M_HDREXTSZ_OFF);

    if (hdExtOffset == 0 || hdExtSize != Q9M_INITEXT_SIZE)
        return Q9M_DEFAULT_CPU_COUNT; // no extension or an unknown one

    if (hdExtOffset + Q9M_INITEXT_SIZE > availableLen)
        return Q9M_DEFAULT_CPU_COUNT; // outside the readable area

    ext = initModAddr + hdExtOffset;

    if (Q9M_ReadU32BE(ext) != Q9M_INITEXT_MAGIC)
        return Q9M_DEFAULT_CPU_COUNT;
    if (Q9M_ReadU16BE(ext + 4) != Q9M_INITEXT_VERSION)
        return Q9M_DEFAULT_CPU_COUNT;

    {
        Q9_u32 cpuCount = Q9M_ReadU32BE(ext + 8);
        if (cpuCount == 0)
            return Q9M_DEFAULT_CPU_COUNT;
        return cpuCount;
    }
}
