//-------------------------------------------------------------------------------------------------
// File:         q9m68k_modsearch.c
//
// Description:  Search for a module by name in a list of memory regions. At start-up the
//               kernel uses it once, for the init module; the name is a parameter so the same
//               search can serve other lookups. Per candidate: sync word and header parity
//               (q9m68k_modcheck.c), then a case-insensitive name compare. The scan does not
//               stop at the first match: of several modules with the same name the one with
//               the highest revision wins.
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
// Testing: Q9M_NamesMatch is covered by tests/test_q9m68k_modsearch.c. The scan itself reads
// 32-bit addresses and needs a buffer below 4 GiB, which the macOS test host cannot map; it
// is covered by the emulator runs.

#include "q9m68k_config.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;
typedef unsigned char  Q9_u8;

extern int Q9M_CheckSyncWord(const Q9_u8 *addr, Q9_u32 availableLen);      // q9m68k_modcheck.c
extern int Q9M_ValidModuleHeader(const Q9_u8 *addr, Q9_u32 availableLen);  // q9m68k_modcheck.c

// Module header offsets.
#define Q9M_MH_SIZE     0x04
#define Q9M_MH_NAME     0x0C
#define Q9M_MH_REVS     0x15

#define Q9M_SCAN_STEP   2   // word boundary: step after an invalid candidate

// Upper bound for the number of regions. Q9M_BootList (q9m68k_entry.a) ends with a zero entry;
// the bound only protects against a missing or damaged end mark.
#define Q9M_MAX_REGIONS 64

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ReadU32BE
// Description:  Reads a big-endian long from a byte buffer, independent of alignment.
// Parameter:    const Q9_u8 *p                   first byte
// Return:       Q9_u32                           value
//-------------------------------------------------------------------------------------------------
static Q9_u32 Q9M_ReadU32BE(const Q9_u8 *p)
{
    return ((Q9_u32)p[0] << 24) | ((Q9_u32)p[1] << 16) |
           ((Q9_u32)p[2] << 8) | (Q9_u32)p[3];
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_NamesMatch
// Description:  Case-insensitive compare of two NUL-terminated names. Never reads more than
//               nameMaxLen bytes of the module name.
// Parameter:    const Q9_u8 *moduleName          name inside the module
//               Q9_u32 nameMaxLen                readable bytes from moduleName
//               const char *targetName           name searched for
// Return:       int                              1 if equal, else 0
//-------------------------------------------------------------------------------------------------
static int Q9M_NamesMatch(const Q9_u8 *moduleName, Q9_u32 nameMaxLen, const char *targetName)
{
    Q9_u32 i;

    for (i = 0; i < nameMaxLen; i++) {
        Q9_u8 a = moduleName[i];
        Q9_u8 b = (Q9_u8)targetName[i];
        Q9_u8 aLower = (a >= 'A' && a <= 'Z') ? (Q9_u8)(a + ('a' - 'A')) : a;
        Q9_u8 bLower = (b >= 'A' && b <= 'Z') ? (Q9_u8)(b + ('a' - 'A')) : b;

        if (aLower != bLower)
            return 0;
        if (a == 0)                 // both names end here
            return 1;
    }
    return 0;                       // no end within nameMaxLen: no safe match
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_FindModuleByName
// Description:  Searches all regions of a list for a module with the given name.
// Parameter:    const Q9_u8 *regionList          pairs {base, length} of 4 bytes each, ended
//                                                by base 0 (format of Q9M_BootList)
//               const char *targetName           NUL-terminated name, at most 63 characters
//               Q9_u32 *outAvailableLen          optional: receives the bytes from the match
//                                                to the end of its region, so the caller can
//                                                read fields beyond the $30-byte header safely
// Return:       const Q9_u8 *                    best match, 0 if none
//-------------------------------------------------------------------------------------------------
const Q9_u8 *Q9M_FindModuleByName(const Q9_u8 *regionList, const char *targetName, Q9_u32 *outAvailableLen)
{
    const Q9_u8 *bestMatch = 0;
    Q9_u32 bestRevision = 0;
    Q9_u32 bestAvailableLen = 0;
    Q9_u32 regionIndex;

    if (regionList == 0 || targetName == 0)
        return 0;

    for (regionIndex = 0; regionIndex < Q9M_MAX_REGIONS; regionIndex++) {
        const Q9_u8 *entry = regionList + (regionIndex * 8);
        Q9_u32 regionBase = Q9M_ReadU32BE(entry);
        Q9_u32 regionLen = Q9M_ReadU32BE(entry + 4);
        Q9_u32 offset = 0;

        if (regionBase == 0)
            break;                  // end of the list

        while (offset + 0x30 <= regionLen) {
            const Q9_u8 *candidate = (const Q9_u8 *)(regionBase + offset);
            Q9_u32 remaining = regionLen - offset;

            if (!Q9M_CheckSyncWord(candidate, remaining)) {
                offset += Q9M_SCAN_STEP;
                continue;
            }
            if (!Q9M_ValidModuleHeader(candidate, remaining)) {
                offset += Q9M_SCAN_STEP;
                continue;
            }

            {
                Q9_u32 moduleSize = Q9M_ReadU32BE(candidate + Q9M_MH_SIZE);
                Q9_u32 nameOffset = Q9M_ReadU32BE(candidate + Q9M_MH_NAME);

                if (moduleSize == 0 || nameOffset >= remaining) {
                    offset += Q9M_SCAN_STEP;   // implausible header: no safe jump
                    continue;
                }

                if (Q9M_NamesMatch(candidate + nameOffset, remaining - nameOffset, targetName)) {
                    Q9_u32 revision = candidate[Q9M_MH_REVS];
                    if (bestMatch == 0 || revision > bestRevision) {
                        bestMatch = candidate;
                        bestRevision = revision;
                        bestAvailableLen = remaining;
                    }
                }

                offset += moduleSize;          // next candidate in this region
            }
        }
    }

    if (outAvailableLen != 0)
        *outAvailableLen = bestAvailableLen;
    return bestMatch;
}
