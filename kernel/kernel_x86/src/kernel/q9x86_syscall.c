//-------------------------------------------------------------------------------------------------
// File:         q9x86_syscall.c
//
// Description:  System call dispatcher following the rules of the Q9/x86 kernel: table chosen by
//               the caller's state, unknown code -> QErr$UnkSvc, edition out of range ->
//               QErr$Param.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_syscall.h"
#include "q9x86_errno.h"

#include <stddef.h>

/* Field offsets of a 14-byte service record. */
#define REC_CODE     0U     /* u16 function code */
#define REC_ROUTINE  2U     /* u32 routine address */
#define REC_RESERVED 6U     /* u32 reserved */
#define REC_EMIN     10U    /* u16 lowest edition */
#define REC_EMAX     12U    /* u16 highest edition */

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_PbGet16
// Description:  Read a little-endian 16-bit field of a parameter block.
// Parameter:    const uint8_t *block             parameter block of the call
//               uint32_t offset                  offset
// Return:       uint16_t                         value
//-------------------------------------------------------------------------------------------------
uint16_t Q9X_PbGet16(const uint8_t *block, uint32_t offset)
{
    return (uint16_t)(block[offset] | ((uint16_t)block[offset + 1U] << 8));
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_PbGet32
// Description:  Read a little-endian 32-bit field of a parameter block.
// Parameter:    const uint8_t *block             parameter block of the call
//               uint32_t offset                  offset
// Return:       uint32_t                         value
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_PbGet32(const uint8_t *block, uint32_t offset)
{
    return (uint32_t)Q9X_PbGet16(block, offset)
        | ((uint32_t)Q9X_PbGet16(block, offset + 2U) << 16);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_PbPut16
// Description:  Write a little-endian 16-bit field of a parameter block.
// Parameter:    uint8_t *block                   parameter block of the call
//               uint32_t offset                  offset
//               uint16_t value                   value
// Return:       void                             no return
//-------------------------------------------------------------------------------------------------
void Q9X_PbPut16(uint8_t *block, uint32_t offset, uint16_t value)
{
    block[offset] = (uint8_t)value;
    block[offset + 1U] = (uint8_t)(value >> 8);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_PbPut32
// Description:  Write a little-endian 32-bit field of a parameter block.
// Parameter:    uint8_t *block                   parameter block of the call
//               uint32_t offset                  offset
//               uint32_t value                   value
// Return:       void                             no return
//-------------------------------------------------------------------------------------------------
void Q9X_PbPut32(uint8_t *block, uint32_t offset, uint32_t value)
{
    Q9X_PbPut16(block, offset, (uint16_t)value);
    Q9X_PbPut16(block, offset + 2U, (uint16_t)(value >> 16));
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SvcInit
// Description:  Bind both dispatch tables to their storage. Every slot starts as "unknown service"
//               with the widest edition range default slot.
// Parameter:    Q9X_SvcTable *table              dispatch tables
//               Q9X_SvcSlot *user                storage for count slots (user-state callers)
//               Q9X_SvcSlot *system              storage for count slots (system-state callers)
//               uint32_t count                   number of function codes
//               Q9X_SvcInvoke invoke             callback that runs a slot's routine
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_SvcInit(Q9X_SvcTable *table, Q9X_SvcSlot *user, Q9X_SvcSlot *system,
                 uint32_t count, Q9X_SvcInvoke invoke)
{
    uint32_t i;

    table->user = user;
    table->system = system;
    table->count = count;
    table->invoke = invoke;
    for (i = 0U; i < count; ++i) {
        user[i].routine = 0U;
        user[i].data = 0U;
        user[i].reserved = 0U;
        user[i].edition_min = 0U;
        user[i].edition_max = 0xFFFFU;
        system[i] = user[i];
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SvcSet
// Description:  Install or remove (routine == 0) a service.
// Parameter:    Q9X_SvcTable *table              dispatch tables
//               uint32_t flags                   Q9X_SVC_USER and/or Q9X_SVC_SYSTEM
//               uint32_t code                    function code
//               uint32_t routine                 service routine
//               uint32_t data                    data pointer for the routine
//               uint32_t reserved                value of the reserved slot field
//               uint16_t edition_min             lowest block edition the routine accepts
//               uint16_t edition_max             highest block edition the routine accepts
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_UNKSVC for a code outside the
//                                                tables.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_SvcSet(Q9X_SvcTable *table, uint32_t flags, uint32_t code,
                    uint32_t routine, uint32_t data, uint32_t reserved,
                    uint16_t edition_min, uint16_t edition_max)
{
    Q9X_SvcSlot slot;

    if (code >= table->count)
        return Q9_ERR_UNKSVC;
    slot.routine = routine;
    slot.data = data;
    slot.reserved = reserved;
    slot.edition_min = edition_min;
    slot.edition_max = edition_max;
    if ((flags & Q9X_SVC_USER) != 0U)
        table->user[code] = slot;
    if ((flags & Q9X_SVC_SYSTEM) != 0U)
        table->system[code] = slot;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SvcRegister
// Description:  Install an array of service records as a system module passes it to Q$Ssvc.
//               Records with a code outside the tables are skipped.
// Parameter:    Q9X_SvcTable *table              dispatch tables
//               uint32_t flags                   Q9X_SVC_USER and/or Q9X_SVC_SYSTEM
//               const uint8_t *records           record_count records of Q9X_SVC_RECORD_SIZE bytes
//               uint32_t record_count            number of records
//               uint32_t data                    data pointer handed to every routine
// Return:       uint32_t                         Q9_ERR_OK, or Q9_ERR_BPADDR when records is NULL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_SvcRegister(Q9X_SvcTable *table, uint32_t flags,
                         const uint8_t *records, uint32_t record_count,
                         uint32_t data)
{
    uint32_t i;

    if (records == NULL && record_count != 0U)
        return Q9_ERR_BPADDR;
    for (i = 0U; i < record_count; ++i) {
        const uint8_t *record = records + i * Q9X_SVC_RECORD_SIZE;

        (void)Q9X_SvcSet(table, flags, Q9X_PbGet16(record, REC_CODE),
                         Q9X_PbGet32(record, REC_ROUTINE), data,
                         Q9X_PbGet32(record, REC_RESERVED),
                         Q9X_PbGet16(record, REC_EMIN),
                         Q9X_PbGet16(record, REC_EMAX));
    }
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SvcDispatch
// Description:  Run one system call and store its error code in the block.
// Parameter:    const Q9X_SvcTable *table        dispatch tables
//               uint8_t *block                   caller's parameter block
//               int system_state                 non-zero: caller runs in system state
//               void *context                    passed through to the invoke callback
// Return:       uint32_t                         The error code (also stored at Q9X_PB_ERROR
//                                                unless the routine returned Q9X_SVC_NO_STATUS).
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_SvcDispatch(const Q9X_SvcTable *table, uint8_t *block,
                         int system_state, void *context)
{
    const Q9X_SvcSlot *slot;
    uint32_t code;
    uint32_t edition;
    uint32_t error;

    if (block == NULL)
        return Q9_ERR_BPADDR;
    code = Q9X_PbGet16(block, Q9X_PB_CODE);
    edition = Q9X_PbGet16(block, Q9X_PB_EDITION);

    if (code >= table->count) {
        error = Q9_ERR_UNKSVC;
    } else {
        slot = system_state ? &table->system[code] : &table->user[code];
        if (slot->routine == 0U)
            error = Q9_ERR_UNKSVC;
        else if (edition < slot->edition_min || edition > slot->edition_max)
            error = Q9_ERR_PARAM;
        else
            error = table->invoke(slot, block, context);
    }

    /* A service that replaced the caller's context owns the block. */
    if (error != Q9X_SVC_NO_STATUS)
        Q9X_PbPut32(block, Q9X_PB_ERROR, error);
    return error;
}
