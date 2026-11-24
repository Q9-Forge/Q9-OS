//-------------------------------------------------------------------------------------------------
// File:         test_q9x86_module.c
//
// Description:  Host regression tests for the Q9/x86 module loader primitives (q9x86_module.c).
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

#include "q9x86_module.h"

#include <assert.h>
#include <string.h>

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
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

//-------------------------------------------------------------------------------------------------
// Function:     refresh_header_parity
// Description:  Recompute the header parity word after a header field was changed.
// Parameter:    uint8_t *module                  module header
// Return:       void                             no return
//-------------------------------------------------------------------------------------------------
static void refresh_header_parity(uint8_t *module)
{
    uint16_t checksum = 0;
    uint32_t i;

    put_u16(module + Q9X_MH_PARITY, 0);
    for (i = 0; i < Q9X_MODULE_HEADER_SIZE; i += 2U)
        checksum ^= (uint16_t)(module[i] | ((uint16_t)module[i + 1U] << 8));
    put_u16(module + Q9X_MH_PARITY, (uint16_t)~checksum);
}

//-------------------------------------------------------------------------------------------------
// Function:     make_module
// Description:  Build a minimal valid 144-byte system module named "kernel".
// Parameter:    uint8_t *module                  module header
// Return:       void                             no return
//-------------------------------------------------------------------------------------------------
static void make_module(uint8_t *module)
{
    memset(module, 0, 160);
    put_u16(module + Q9X_MH_SYNC, Q9X_MODULE_SYNC);
    put_u32(module + Q9X_MH_SIZE, 144U);
    put_u32(module + Q9X_MH_NAME, 0x60U);
    put_u16(module + Q9X_MH_TYLAN, 0x0C01U);
    put_u16(module + Q9X_MH_ATTREV, 0xA003U);
    put_u16(module + Q9X_MH_EDIT, 205U);
    put_u32(module + Q9X_MH_EXEC, 0x70U);
    put_u32(module + Q9X_MH_DATA, 16U);
    put_u32(module + Q9X_MH_STACK, 32U);
    memcpy(module + 0x60U, "kernel", 7);
    refresh_header_parity(module);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Host test of q9x86_module.c.
// Parameter:    void                             no parameter
// Return:       int                              0 when all checks passed
//-------------------------------------------------------------------------------------------------
int main(void)
{
    uint8_t module[160];
    Q9X_ModuleInfo info;
    char name[16];
    char short_name[4];

    /* Valid header: decoded fields, entry address and name. */
    make_module(module);
    assert(Q9X_ValidateModule(module, sizeof(module), &info) == Q9X_MODULE_OK);
    assert(info.type == 0x0C && info.language == 0x01);
    assert(info.attributes == 0xA0 && info.revision == 3 && info.edition == 205);
    assert(!Q9X_ModuleRequiresRelocation(&info));
    assert(Q9X_ModuleEntry(module, 0x00100000U) == 0x00100070U);
    assert(Q9X_ModuleName(module, sizeof(module), name, sizeof(name)) == Q9X_MODULE_OK);
    assert(strcmp(name, "kernel") == 0);
    assert(Q9X_ModuleName(module, sizeof(module), short_name, sizeof(short_name))
           == Q9X_MODULE_BAD_NAME);
    assert(strcmp(short_name, "ker") == 0);

    /* Argument, size and sync failures. */
    assert(Q9X_ValidateModule(NULL, sizeof(module), &info) == Q9X_MODULE_BAD_ARGUMENT);
    assert(Q9X_ValidateModule(module, 0x57U, &info) == Q9X_MODULE_TOO_SMALL);
    assert(Q9X_ValidateModule(module, 143U, &info) == Q9X_MODULE_BAD_SIZE);
    module[0] ^= 1U;
    assert(Q9X_ValidateModule(module, sizeof(module), &info) == Q9X_MODULE_BAD_SYNC);

    /* Parity and name failures. */
    make_module(module);
    module[Q9X_MH_PARITY] ^= 1U;
    assert(Q9X_ValidateModule(module, sizeof(module), &info) == Q9X_MODULE_BAD_PARITY);
    /* The rule used before edition 3 (XOR of all 44 words = 0) is wrong
     * for real modules and must be rejected. */
    make_module(module);
    module[Q9X_MH_PARITY] ^= 0xFFU;
    module[Q9X_MH_PARITY + 1U] ^= 0xFFU;
    assert(Q9X_ValidateModule(module, sizeof(module), &info) == Q9X_MODULE_BAD_PARITY);
    make_module(module);
    put_u32(module + Q9X_MH_NAME, 0x90U);
    assert(Q9X_ValidateModule(module, sizeof(module), &info) == Q9X_MODULE_BAD_NAME);

    /* Data and stack may exceed the module size (run-time memory)... */
    make_module(module);
    put_u32(module + Q9X_MH_DATA, 0x00010000U);
    put_u32(module + Q9X_MH_STACK, 0x00004000U);
    refresh_header_parity(module);
    assert(Q9X_ValidateModule(module, sizeof(module), &info) == Q9X_MODULE_OK);
    assert(info.data_size == 0x00010000U && info.stack_size == 0x00004000U);
    /* ...but their sum must not wrap around 32 bits. */
    put_u32(module + Q9X_MH_DATA, 0xFFFFFFF0U);
    put_u32(module + Q9X_MH_STACK, 0x20U);
    refresh_header_parity(module);
    assert(Q9X_ValidateModule(module, sizeof(module), &info) == Q9X_MODULE_BAD_OFFSET);

    /* idata/idref table offsets: presence and ordering. */
    make_module(module);
    put_u32(module + Q9X_MH_IDATA, 0x78U);
    put_u32(module + Q9X_MH_IDREF, 0x7CU);
    refresh_header_parity(module);
    assert(Q9X_ValidateModule(module, sizeof(module), &info) == Q9X_MODULE_OK);
    assert(Q9X_ModuleRequiresRelocation(&info));
    make_module(module);
    put_u32(module + Q9X_MH_IDATA, 0x7CU);
    put_u32(module + Q9X_MH_IDREF, 0x78U);
    refresh_header_parity(module);
    assert(Q9X_ValidateModule(module, sizeof(module), &info) == Q9X_MODULE_BAD_OFFSET);

    /* Full relocation run: zero fill, init data, code and data pointers. */
    make_module(module);
    put_u32(module + Q9X_MH_NAME, 0x50U);
    memcpy(module + 0x50U, "reloc", 6);
    put_u32(module + Q9X_MH_IDATA, 0x60U);
    put_u32(module + Q9X_MH_IDREF, 0x70U);
    put_u32(module + 0x60U, 4U);       /* zero-fill four bytes */
    put_u32(module + 0x64U, 8U);       /* one initialized-data payload */
    put_u32(module + 0x68U, 0x10U);
    put_u32(module + 0x6CU, 0x20U);
    put_u16(module + 0x70U, 0U);       /* code-pointer block */
    put_u16(module + 0x72U, 1U);
    put_u16(module + 0x74U, 4U);
    put_u16(module + 0x76U, 0U);       /* end code-pointer list */
    put_u16(module + 0x78U, 0U);
    put_u16(module + 0x7AU, 0U);       /* data-pointer block */
    put_u16(module + 0x7CU, 1U);
    put_u16(module + 0x7EU, 8U);
    put_u16(module + 0x80U, 0U);       /* end data-pointer list */
    put_u16(module + 0x82U, 0U);
    refresh_header_parity(module);
    {
        uint8_t data[16];

        memset(data, 0xEE, sizeof(data));
        assert(Q9X_ApplyRelocations(module, sizeof(module), data, sizeof(data),
                                    0x00100000U, 0x00200000U) == Q9X_MODULE_OK);
        assert(data[0] == 0 && data[1] == 0 && data[2] == 0 && data[3] == 0);
        assert(data[4] == 0x10 && data[5] == 0x00 && data[6] == 0x10 && data[7] == 0x00);
        assert(data[8] == 0x20 && data[9] == 0x00 && data[10] == 0x20 && data[11] == 0x00);
        assert(data[12] == 0 && data[15] == 0);   /* remainder zeroed */

        /* A data area smaller than header field data is rejected. */
        assert(Q9X_ApplyRelocations(module, sizeof(module), data, 8U,
                                    0x00100000U, 0x00200000U)
               == Q9X_MODULE_BAD_RELOCATION);

        /* A relocation target outside the data area is rejected. */
        put_u16(module + 0x74U, 14U);
        refresh_header_parity(module);
        assert(Q9X_ApplyRelocations(module, sizeof(module), data, sizeof(data),
                                    0x00100000U, 0x00200000U)
               == Q9X_MODULE_BAD_RELOCATION);
    }
    return 0;
}
