//-------------------------------------------------------------------------------------------------
// File:         q9m68k_date.c
//
// Description:  Date conversion: Q$Julian (callcode $20) and Q$Gregor (callcode $54). Delegates
//               all calendar and Julian arithmetic to kernel_common/q9k_date while keeping the
//               68k scratch-cell bridge intact.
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
// 26-12-06| 0.11| Delegate calendar and Julian arithmetic to kernel_common/q9k_date        | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9m68k_config.h"
#include "q9k_date.h"
#include "q9k_errno.h"

typedef unsigned long  Q9_u32;
typedef unsigned short Q9_u16;

// Scratch cells shared by both calls (after the Q$GPrDsc block at $1918..$1928). Both fields
// are input and output.
#ifndef Q9M_DATE_SCRATCH_TIME
#define Q9M_DATE_SCRATCH_TIME    0x1930UL // Q9_u32: D0.l in/out
#endif
#ifndef Q9M_DATE_SCRATCH_DATE
#define Q9M_DATE_SCRATCH_DATE    0x1934UL // Q9_u32: D1.l in/out
#endif
#ifndef Q9M_DATE_SCRATCH_ERROR
#define Q9M_DATE_SCRATCH_ERROR   0x1938UL // Q9_u32: D1.w out on error
#endif
#ifndef Q9M_DATE_SCRATCH_SUCCESS
#define Q9M_DATE_SCRATCH_SUCCESS 0x193CUL // Q9_u32: 0/1
#endif

#define Q9M_E_BPADDR Q9K_ERR_BPADDR // bad parameter or address

static Q9_u32 Q9M_GetU32(Q9_u32 addr) { return *(volatile Q9_u32 *)addr; }
static void   Q9M_SetU32(Q9_u32 addr, Q9_u32 value) { *(volatile Q9_u32 *)addr = value; }

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_JulianFromDate
// Description:  Calendar date to Q9 midnight-based day number.
// Parameter:    Q9_u32 year, month, day          calendar date
// Return:       Q9_u32                           day number, 0 for an invalid date
//-------------------------------------------------------------------------------------------------
Q9_u32 Q9M_JulianFromDate(Q9_u32 year, Q9_u32 month, Q9_u32 day)
{
    return (Q9_u32)q9k_date_to_julian((uint32_t)year, (uint32_t)month, (uint32_t)day);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_DateFromJulian
// Description:  Day number to calendar date (inverse of Q9M_JulianFromDate).
// Parameter:    Q9_u32 julian                    day number
//               Q9_u32 *outYear, *outMonth, *outDay   receive the date
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_DateFromJulian(Q9_u32 julian, Q9_u32 *outYear, Q9_u32 *outMonth,
                        Q9_u32 *outDay)
{
    uint32_t year = 0U;
    uint32_t month = 0U;
    uint32_t day = 0U;

    q9k_date_from_julian((uint32_t)julian, &year, &month, &day);
    *outYear = (Q9_u32)year;
    *outMonth = (Q9_u32)month;
    *outDay = (Q9_u32)day;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcJulian
// Description:  Q$Julian: packed time and date to seconds and day number.
// Parameter:    Q9_u32 packedTime                00hhmmss
//               Q9_u32 packedDate                yyyymmdd
//               Q9_u32 *outSeconds               receives the seconds since midnight
//               Q9_u32 *outJulian                receives the day number
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcJulian(Q9_u32 packedTime, Q9_u32 packedDate,
                   Q9_u32 *outSeconds, Q9_u32 *outJulian, Q9_u16 *outError)
{
    uint32_t seconds = 0U;
    uint32_t julian = 0U;

    *outError = 0;
    *outSeconds = 0;
    *outJulian = 0;

    if (!q9k_date_pack_julian((uint32_t)packedTime, (uint32_t)packedDate,
                              &seconds, &julian)) {
        *outError = Q9M_E_BPADDR;
        return 0;
    }

    *outSeconds = (Q9_u32)seconds;
    *outJulian = (Q9_u32)julian;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcGregor
// Description:  Q$Gregor: seconds and day number to packed time and date.
// Parameter:    Q9_u32 seconds                   seconds since midnight
//               Q9_u32 julian                    day number
//               Q9_u32 *outTime                  receives 00hhmmss
//               Q9_u32 *outDate                  receives yyyymmdd
//               Q9_u16 *outError                 receives the error number
// Return:       int                              1 on success, 0 on failure
//-------------------------------------------------------------------------------------------------
int Q9M_ProcGregor(Q9_u32 seconds, Q9_u32 julian,
                   Q9_u32 *outTime, Q9_u32 *outDate, Q9_u16 *outError)
{
    uint32_t packedTime = 0U;
    uint32_t packedDate = 0U;

    *outError = 0;
    *outTime = 0;
    *outDate = 0;

    if (!q9k_date_unpack_gregor((uint32_t)seconds, (uint32_t)julian,
                                &packedTime, &packedDate)) {
        *outError = Q9M_E_BPADDR;
        return 0;
    }

    *outTime = (Q9_u32)packedTime;
    *outDate = (Q9_u32)packedDate;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9M_SysJulianImpl / Q9M_SysGregorImpl
// Description:  Bridges from the assembler entries through the scratch cells.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_SysJulianImpl(void)
{
    Q9_u32 seconds = 0, julian = 0;
    Q9_u16 err = 0;

    if (Q9M_ProcJulian(Q9M_GetU32(Q9M_DATE_SCRATCH_TIME),
                       Q9M_GetU32(Q9M_DATE_SCRATCH_DATE),
                       &seconds, &julian, &err)) {
        Q9M_SetU32(Q9M_DATE_SCRATCH_TIME, seconds);
        Q9M_SetU32(Q9M_DATE_SCRATCH_DATE, julian);
        Q9M_SetU32(Q9M_DATE_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_DATE_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_DATE_SCRATCH_SUCCESS, 0UL);
    }
}

void Q9M_SysGregorImpl(void)
{
    Q9_u32 packedTime = 0, packedDate = 0;
    Q9_u16 err = 0;

    if (Q9M_ProcGregor(Q9M_GetU32(Q9M_DATE_SCRATCH_TIME),
                       Q9M_GetU32(Q9M_DATE_SCRATCH_DATE),
                       &packedTime, &packedDate, &err)) {
        Q9M_SetU32(Q9M_DATE_SCRATCH_TIME, packedTime);
        Q9M_SetU32(Q9M_DATE_SCRATCH_DATE, packedDate);
        Q9M_SetU32(Q9M_DATE_SCRATCH_SUCCESS, 1UL);
    } else {
        Q9M_SetU32(Q9M_DATE_SCRATCH_ERROR, (Q9_u32)err);
        Q9M_SetU32(Q9M_DATE_SCRATCH_SUCCESS, 0UL);
    }
}
