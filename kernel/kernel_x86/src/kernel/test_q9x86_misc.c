//-------------------------------------------------------------------------------------------------
// File:         test_q9x86_misc.c
//
// Description:  Host tests for the formatter (q9x86_fmt.c) and the system call dispatcher
//               (q9x86_syscall.c).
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

#include "q9x86_fmt.h"
#include "q9x86_syscall.h"
#include "q9x86_errno.h"

#include <assert.h>
#include <string.h>

/* ---- formatter ------------------------------------------------------------ */

static char out[128];
static int out_length;

//-------------------------------------------------------------------------------------------------
// Function:     capture
// Description:  Output callback: append to the capture buffer.
// Parameter:    void *context                    register frame of the caller
//               char c                           character
// Return:       void                             no return
//-------------------------------------------------------------------------------------------------
static void capture(void *context, char c)
{
    (void)context;
    out[out_length++] = c;
    out[out_length] = '\0';
}

//-------------------------------------------------------------------------------------------------
// Function:     format
// Description:  Format into the capture buffer and return the emitted length.
// Parameter:    const char *text                 text
// Return:       int                              emitted length
//-------------------------------------------------------------------------------------------------
static int format(const char *text, ...)
{
    va_list args;
    int count;

    out_length = 0;
    out[0] = '\0';
    va_start(args, text);
    count = Q9X_VFormat(capture, NULL, text, args);
    va_end(args);
    return count;
}

/* ---- system call dispatcher ------------------------------------------------- */

#define SLOTS        0x80U      /* table size used by the test */
#define ROUTINE_DOUBLE 1U       /* routine id: double parameter 0 */
#define ROUTINE_ADD    2U       /* routine id: add the slot's data value */

//-------------------------------------------------------------------------------------------------
// Function:     invoke
// Description:  Test stand-in for the kernel's routine call: the slot's routine field is an id
//               here, not an address. Counts the calls in *context.
// Parameter:    const Q9X_SvcSlot *slot          dispatch slot
//               uint8_t *block                   parameter block
//               void *context                    int counter
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BNAM (parameter 0 is 0) or
//                                                Q9X_SVC_NO_STATUS (parameter 0 is 99).
//-------------------------------------------------------------------------------------------------
static uint32_t invoke(const Q9X_SvcSlot *slot, uint8_t *block, void *context)
{
    uint32_t value = Q9X_PbGet32(block, Q9X_PB_P0);

    ++*(int *)context;
    if (slot->routine == ROUTINE_ADD) {
        Q9X_PbPut32(block, Q9X_PB_P0, value + slot->data);
        return Q9_ERR_OK;
    }
    if (value == 0U)
        return Q9_ERR_BNAM;
    if (value == 99U)
        return Q9X_SVC_NO_STATUS;       /* leave the block alone */
    Q9X_PbPut32(block, Q9X_PB_P0, value * 2U);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     make_block
// Description:  Prepare a parameter block header; the error field starts as garbage.
// Parameter:    uint8_t *block                   parameter block of the call
//               uint16_t code                    service code
//               uint16_t edition                 block edition
//               uint32_t value                   value
// Return:       void                             no return
//-------------------------------------------------------------------------------------------------
static void make_block(uint8_t *block, uint16_t code, uint16_t edition,
                       uint32_t value)
{
    memset(block, 0, Q9X_PB_MAXSIZE);
    Q9X_PbPut16(block, Q9X_PB_CODE, code);
    Q9X_PbPut16(block, Q9X_PB_EDITION, edition);
    Q9X_PbPut32(block, Q9X_PB_ERROR, 0x5A5A5A5AU);
    Q9X_PbPut32(block, Q9X_PB_PARAMSIZE, Q9X_PB_MAXSIZE);
    Q9X_PbPut32(block, Q9X_PB_P0, value);
}

//-------------------------------------------------------------------------------------------------
// Function:     make_record
// Description:  Fill one 14-byte service record.
// Parameter:    uint8_t *record                  record to fill
//               uint16_t code                    service code
//               uint32_t routine                 routine address
//               uint16_t edition_min             lowest edition
//               uint16_t edition_max             highest edition
// Return:       void                             no return
//-------------------------------------------------------------------------------------------------
static void make_record(uint8_t *record, uint16_t code, uint32_t routine,
                        uint16_t edition_min, uint16_t edition_max)
{
    Q9X_PbPut16(record, 0U, code);
    Q9X_PbPut32(record, 2U, routine);
    Q9X_PbPut32(record, 6U, 0x11223344U);       /* reserved */
    Q9X_PbPut16(record, 10U, edition_min);
    Q9X_PbPut16(record, 12U, edition_max);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Host test of q9x86_misc.c.
// Parameter:    void                             no parameter
// Return:       int                              0 when all checks passed
//-------------------------------------------------------------------------------------------------
int main(void)
{
    static Q9X_SvcSlot user[SLOTS];
    static Q9X_SvcSlot system[SLOTS];
    Q9X_SvcTable table;
    uint8_t block[Q9X_PB_MAXSIZE];
    uint8_t records[3U * Q9X_SVC_RECORD_SIZE];
    int calls = 0;

    /* Formatter: plain text, numbers, padding, strings. */
    assert(format("abc") == 3 && strcmp(out, "abc") == 0);
    assert(format("%d %d %u", 0, -42, 4000000000U) == 16);
    assert(strcmp(out, "0 -42 4000000000") == 0);
    format("%x %X %08x %4x", 0xbeefU, 0xBEEFU, 0x1234U, 0xabU);
    assert(strcmp(out, "beef BEEF 00001234   ab") == 0);
    format("%5d|%05d|%-", -12, -12);
    assert(strcmp(out, "  -12|-0012|%-") == 0);
    format("%s|%6s|%c|%%|%s", "q9", "os", 'x', (const char *)NULL);
    assert(strcmp(out, "q9|    os|x|%|(null)") == 0);
    format("%lu%", 7U);
    assert(strcmp(out, "7") == 0);

    /* The slot has the 16-byte layout of the Q9 dispatch table. */
    assert(sizeof(Q9X_SvcSlot) == 16U);

    /* Dispatcher set-up: 0x42 for user callers (editions 1-2), another
     * routine for system callers, 0x50 for system callers only. */
    Q9X_SvcInit(&table, user, system, SLOTS, invoke);
    assert(Q9X_SvcSet(&table, Q9X_SVC_USER, SLOTS, ROUTINE_DOUBLE, 0U, 0U,
                      1U, 1U) == Q9_ERR_UNKSVC);        /* beyond the count */
    assert(Q9X_SvcSet(&table, Q9X_SVC_USER, 0x42U, ROUTINE_DOUBLE, 0U, 0U,
                      1U, 2U) == Q9_ERR_OK);
    assert(Q9X_SvcSet(&table, Q9X_SVC_SYSTEM, 0x42U, ROUTINE_ADD, 1U, 0U,
                      1U, 1U) == Q9_ERR_OK);
    assert(Q9X_SvcSet(&table, Q9X_SVC_SYSTEM, 0x50U, ROUTINE_ADD, 1U, 0U,
                      1U, 1U) == Q9_ERR_OK);
    assert(Q9X_SvcDispatch(&table, NULL, 0, &calls) == Q9_ERR_BPADDR);

    /* Unknown codes: empty slot, code beyond the count, system-only code. */
    make_block(block, 0x43U, 1U, 5U);
    assert(Q9X_SvcDispatch(&table, block, 0, &calls) == Q9_ERR_UNKSVC);
    assert(Q9X_PbGet32(block, Q9X_PB_ERROR) == Q9_ERR_UNKSVC);
    make_block(block, (uint16_t)SLOTS, 1U, 5U);
    assert(Q9X_SvcDispatch(&table, block, 1, &calls) == Q9_ERR_UNKSVC);
    make_block(block, 0x50U, 1U, 5U);
    assert(Q9X_SvcDispatch(&table, block, 0, &calls) == Q9_ERR_UNKSVC);
    assert(calls == 0);

    /* Edition range: 0 and 3 are rejected, 2 is accepted. */
    make_block(block, 0x42U, 0U, 21U);
    assert(Q9X_SvcDispatch(&table, block, 0, &calls) == Q9_ERR_PARAM);
    make_block(block, 0x42U, 3U, 21U);
    assert(Q9X_SvcDispatch(&table, block, 0, &calls) == Q9_ERR_PARAM);
    assert(Q9X_PbGet32(block, Q9X_PB_ERROR) == Q9_ERR_PARAM && calls == 0);
    make_block(block, 0x42U, 2U, 21U);
    assert(Q9X_SvcDispatch(&table, block, 0, &calls) == Q9_ERR_OK);
    assert(Q9X_PbGet32(block, Q9X_PB_P0) == 42U);
    assert(Q9X_PbGet32(block, Q9X_PB_ERROR) == Q9_ERR_OK && calls == 1);
    assert(Q9X_PbGet32(block, Q9X_PB_PARAMSIZE) == Q9X_PB_MAXSIZE);

    /* The caller's state selects the table. */
    make_block(block, 0x42U, 1U, 21U);
    assert(Q9X_SvcDispatch(&table, block, 1, &calls) == Q9_ERR_OK);
    assert(Q9X_PbGet32(block, Q9X_PB_P0) == 22U && calls == 2);
    make_block(block, 0x50U, 1U, 7U);
    assert(Q9X_SvcDispatch(&table, block, 1, &calls) == Q9_ERR_OK);
    assert(Q9X_PbGet32(block, Q9X_PB_P0) == 8U && calls == 3);

    /* Service error is stored at offset 4. */
    make_block(block, 0x42U, 1U, 0U);
    assert(Q9X_SvcDispatch(&table, block, 0, &calls) == Q9_ERR_BNAM);
    assert(Q9X_PbGet32(block, Q9X_PB_ERROR) == Q9_ERR_BNAM && calls == 4);

    /* NO_STATUS: the error field is left as the caller wrote it. */
    make_block(block, 0x42U, 1U, 99U);
    assert(Q9X_SvcDispatch(&table, block, 0, &calls) == Q9X_SVC_NO_STATUS);
    assert(Q9X_PbGet32(block, Q9X_PB_ERROR) == 0x5A5A5A5AU && calls == 5);

    /* Removing a service makes its code unknown again. */
    assert(Q9X_SvcSet(&table, Q9X_SVC_USER, 0x42U, 0U, 0U, 0U, 0U, 0xFFFFU)
           == Q9_ERR_OK);
    make_block(block, 0x42U, 1U, 21U);
    assert(Q9X_SvcDispatch(&table, block, 0, &calls) == Q9_ERR_UNKSVC);

    /* Registration from service records (Q$Ssvc): three records, the
     * last one with a code outside the table is skipped. */
    make_record(records, 0x60U, ROUTINE_ADD, 1U, 1U);
    make_record(records + Q9X_SVC_RECORD_SIZE, 0x61U, ROUTINE_DOUBLE, 2U, 4U);
    make_record(records + 2U * Q9X_SVC_RECORD_SIZE, 0x1234U, ROUTINE_ADD,
                1U, 1U);
    assert(Q9X_SvcRegister(&table, Q9X_SVC_USER | Q9X_SVC_SYSTEM, records, 3U,
                           100U) == Q9_ERR_OK);
    assert(Q9X_SvcRegister(&table, Q9X_SVC_USER, NULL, 1U, 0U) == Q9_ERR_BPADDR);
    assert(user[0x60U].routine == ROUTINE_ADD && user[0x60U].data == 100U);
    assert(user[0x60U].reserved == 0x11223344U);
    assert(system[0x61U].edition_min == 2U && system[0x61U].edition_max == 4U);
    make_block(block, 0x60U, 1U, 5U);
    assert(Q9X_SvcDispatch(&table, block, 0, &calls) == Q9_ERR_OK);
    assert(Q9X_PbGet32(block, Q9X_PB_P0) == 105U);     /* data pointer used */
    make_block(block, 0x61U, 1U, 5U);
    assert(Q9X_SvcDispatch(&table, block, 1, &calls) == Q9_ERR_PARAM);
    make_block(block, 0x61U, 4U, 5U);
    assert(Q9X_SvcDispatch(&table, block, 1, &calls) == Q9_ERR_OK);
    assert(Q9X_PbGet32(block, Q9X_PB_P0) == 10U);
    return 0;
}
