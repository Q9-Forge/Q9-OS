//-------------------------------------------------------------------------------------------------
// File:         test_q9x86_initmod.c
//
// Description:  Host tests for the init module reader (q9x86_initmod.c).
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

#include "q9x86_initmod.h"
#include "q9x86_errno.h"

#include <assert.h>
#include <string.h>

#define RECORD   0x58U          /* configuration record = execution offset */
#define STRINGS  0xC0U          /* start of the string area */
#define SIZE     0x100U         /* module size */

//-------------------------------------------------------------------------------------------------
// Function:     put_u16
// Description:  Store a little-endian 16-bit value.
// Parameter:    uint8_t *p                       process
//               uint16_t value                   value
// Return:       void                             no return
//-------------------------------------------------------------------------------------------------
static void put_u16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

//-------------------------------------------------------------------------------------------------
// Function:     put_u32
// Description:  Store a little-endian 32-bit value.
// Parameter:    uint8_t *p                       process
//               uint32_t value                   value
// Return:       void                             no return
//-------------------------------------------------------------------------------------------------
static void put_u32(uint8_t *p, uint32_t value)
{
    put_u16(p, (uint16_t)value);
    put_u16(p + 2, (uint16_t)(value >> 16));
}

//-------------------------------------------------------------------------------------------------
// Function:     fix_parity
// Description:  Recompute the header parity (complement of the XOR of the header).
// Parameter:    uint8_t *module                  module header
// Return:       void                             no return
//-------------------------------------------------------------------------------------------------
static void fix_parity(uint8_t *module)
{
    uint16_t checksum = 0;
    uint32_t i;

    put_u16(module + Q9X_MH_PARITY, 0);
    for (i = 0; i < Q9X_MODULE_HEADER_SIZE; i += 2U)
        checksum ^= (uint16_t)(module[i] | ((uint16_t)module[i + 1U] << 8));
    put_u16(module + Q9X_MH_PARITY, (uint16_t)~checksum);
}

//-------------------------------------------------------------------------------------------------
// Function:     make_init
// Description:  Build an init module: header, configuration record at 0x58, strings "init",
//               "sysgo", "-x 1" and "/term" in the string area.
// Parameter:    uint8_t *module                  destination, SIZE bytes
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void make_init(uint8_t *module)
{
    uint8_t *record = module + RECORD;

    memset(module, 0, SIZE);
    put_u16(module + Q9X_MH_SYNC, Q9X_MODULE_SYNC);
    put_u32(module + Q9X_MH_SIZE, SIZE);
    put_u32(module + Q9X_MH_NAME, STRINGS);
    put_u16(module + Q9X_MH_TYLAN, 0x0C00U);
    put_u16(module + Q9X_MH_ATTREV, 0x8000U);
    put_u32(module + Q9X_MH_EXEC, RECORD);
    memcpy(module + STRINGS, "init\0sysgo\0-x 1\0/term", 22);

    put_u32(record + 0x14U, STRINGS + 5U);      /* first process: "sysgo" */
    put_u32(record + 0x18U, STRINGS + 11U);     /* parameters: "-x 1" */
    put_u32(record + 0x20U, STRINGS + 16U);     /* console: "/term" */
    put_u16(record + 0x3CU, 64U);               /* processes */
    put_u16(record + 0x3EU, 48U);               /* paths */
    put_u16(record + 0x40U, 32U);               /* events */
    put_u16(record + 0x42U, 1000U);             /* ticks per second */
    put_u16(record + 0x44U, 1U);                /* slice */
    put_u16(record + 0x46U, 128U);              /* system priority */
    put_u16(record + 0x48U, 3U);                /* minimum priority */
    put_u16(record + 0x4AU, 255U);              /* maximum age */
    put_u16(record + 0x4CU, 256U);              /* services */
    put_u16(record + 0x4EU, 1U);                /* CPU flags */
    record[0x56U] = 0x20U;                      /* compatibility flags */
    put_u16(record + 0x58U, 32U);               /* maximum signals */
    put_u32(record + 0x5AU, STRINGS + 16U);     /* pre-I/O list (unaligned) */
    fix_parity(module);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Host test of q9x86_initmod.c.
// Parameter:    void                             no parameter
// Return:       int                              0 when all checks passed
//-------------------------------------------------------------------------------------------------
int main(void)
{
    static uint8_t module[SIZE];
    Q9X_ModuleInfo info;
    Q9X_InitConfig config;

    /* Complete record: strings and numbers. */
    make_init(module);
    assert(Q9X_ValidateModule(module, SIZE, &info) == Q9X_MODULE_OK);
    assert(Q9X_InitParse(module, &info, &config) == Q9_ERR_OK);
    assert(strcmp(config.sysgo, "sysgo") == 0);
    assert(strcmp(config.sysgo_params, "-x 1") == 0);
    assert(strcmp(config.console, "/term") == 0);
    assert(strcmp(config.preio, "/term") == 0);
    assert(config.ioman[0] == '\0' && config.extensions[0] == '\0');
    assert(config.install_name[0] == '\0' && config.ticker[0] == '\0');
    assert(config.procs == 64U && config.paths == 48U && config.events == 32U);
    assert(config.ticks_per_second == 1000U && config.slice == 1U);
    assert(config.system_priority == 128U && config.min_priority == 3U);
    assert(config.max_age == 255U && config.services == 256U);
    assert(config.cpu_flags == 1U && config.compat == 0x20U);
    assert(config.max_signals == 32U);

    /* A name offset outside the module is rejected. */
    put_u32(module + RECORD + 0x14U, SIZE);
    assert(Q9X_InitParse(module, &info, &config) == Q9_ERR_BMID);

    /* A name without terminator inside the module is rejected. */
    make_init(module);
    memset(module + SIZE - 4U, 'x', 4U);
    put_u32(module + RECORD + 0x30U, SIZE - 4U);
    assert(Q9X_InitParse(module, &info, &config) == Q9_ERR_BMID);

    /* The record must fit between the header and the module end. */
    make_init(module);
    put_u32(module + Q9X_MH_EXEC, SIZE - 0x40U);
    fix_parity(module);
    assert(Q9X_ValidateModule(module, SIZE, &info) == Q9X_MODULE_OK);
    assert(Q9X_InitParse(module, &info, &config) == Q9_ERR_BMID);
    put_u32(module + Q9X_MH_EXEC, 0x20U);
    fix_parity(module);
    assert(Q9X_ValidateModule(module, SIZE, &info) == Q9X_MODULE_OK);
    assert(Q9X_InitParse(module, &info, &config) == Q9_ERR_BMID);

    assert(Q9X_InitParse(NULL, &info, &config) == Q9_ERR_PARAM);
    return 0;
}
