//-------------------------------------------------------------------------------------------------
// File:         q9x86_module.c
//
// Description:  Bounds-checked Q9/x86 module header handling and initialized-data relocation.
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
#include "q9x86_config.h"
#include "q9x86_string.h"

#include <stddef.h>

#if Q9X_CFG_VALIDATE_NATIVE_ADDRESS
int Q9X_NativeModuleAddressValid(const uint8_t *module, uint32_t entry_address);
#endif

/* ---- little-endian byte access helpers -------------------------------- */

//-------------------------------------------------------------------------------------------------
// Function:     read_u16_le
// Description:  Read an unaligned little-endian 16-bit value.
// Parameter:    const uint8_t *p                 process
// Return:       uint16_t                         value
//-------------------------------------------------------------------------------------------------
static uint16_t read_u16_le(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

//-------------------------------------------------------------------------------------------------
// Function:     read_u32_le
// Description:  Read an unaligned little-endian 32-bit value.
// Parameter:    const uint8_t *p                 process
// Return:       uint32_t                         value
//-------------------------------------------------------------------------------------------------
static uint32_t read_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0]
        | ((uint32_t)p[1] << 8)
        | ((uint32_t)p[2] << 16)
        | ((uint32_t)p[3] << 24);
}

//-------------------------------------------------------------------------------------------------
// Function:     write_u32_le
// Description:  Write an unaligned little-endian 32-bit value.
// Parameter:    uint8_t *p                       process
//               uint32_t value                   value
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void write_u32_le(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

//-------------------------------------------------------------------------------------------------
// Function:     range_is_inside
// Description:  Whether [offset, offset+length) lies inside [0, size).
// Parameter:    uint32_t offset                  offset
//               uint32_t length                  length in bytes
//               uint32_t size                    size in bytes
// Return:       int                              non-zero when inside
//-------------------------------------------------------------------------------------------------
static int range_is_inside(uint32_t offset, uint32_t length, uint32_t size)
{
    return offset <= size && length <= size - offset;
}

//-------------------------------------------------------------------------------------------------
// Function:     apply_relocation_list
// Description:  Walk one terminated list of {high_word, count, offsets...} blocks and add base to
//               every referenced 32-bit value in the data area.
// Parameter:    const uint8_t *module            module image holding the list
//               uint32_t module_size             size of the module image
//               uint8_t *data                    static data area that is patched
//               uint32_t data_size               size of the data area
//               uint32_t *cursor                 in: list start offset, out: offset after the list
//               uint32_t base                    value added to each referenced location
// Return:       int                              1 on success, 0 when the list leaves the module
//                                                or the data area.
//-------------------------------------------------------------------------------------------------
static int apply_relocation_list(const uint8_t *module,
                                 uint32_t module_size,
                                 uint8_t *data,
                                 uint32_t data_size,
                                 uint32_t *cursor,
                                 uint32_t base)
{
    uint16_t high;
    uint16_t count;

    for (;;) {
        uint32_t i;

        if (!range_is_inside(*cursor, 4U, module_size))
            return 0;
        high = read_u16_le(module + *cursor);
        count = read_u16_le(module + *cursor + 2U);
        *cursor += 4U;
        if (count == 0U)
            return 1;                      /* terminator block */
        if (count > (module_size - *cursor) / 2U)
            return 0;
        for (i = 0U; i < count; ++i) {
            uint32_t offset = ((uint32_t)high << 16)
                + read_u16_le(module + *cursor);
            uint32_t old_value;

            *cursor += 2U;
            if (!range_is_inside(offset, 4U, data_size))
                return 0;
            old_value = read_u32_le(data + offset);
            write_u32_le(data + offset, old_value + base);
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ValidateModule
// Description:  Check sync word, size, name, entry offset, table offsets and the header parity of
//               a module and decode the header fields.
// Parameter:    const uint8_t *module            raw module bytes (may be unaligned)
//               uint32_t available_size          number of readable bytes at module
//               Q9X_ModuleInfo *info             receives the decoded header on success
// Return:       enum Q9X_ModuleError             Q9X_MODULE_OK or the first failing check.
//-------------------------------------------------------------------------------------------------
enum Q9X_ModuleError Q9X_ValidateModule(const uint8_t *module,
                                        uint32_t available_size,
                                        Q9X_ModuleInfo *info)
{
    uint32_t module_size;
    uint32_t name_offset;
    uint32_t exec_offset;
    uint32_t data_size;
    uint32_t stack_size;
    uint32_t idata_offset;
    uint32_t idref_offset;
    uint32_t i;
    uint16_t checksum;

    if (module == NULL || info == NULL)
        return Q9X_MODULE_BAD_ARGUMENT;
    if (available_size < Q9X_MODULE_HEADER_SIZE)
        return Q9X_MODULE_TOO_SMALL;
    if (read_u16_le(module + Q9X_MH_SYNC) != Q9X_MODULE_SYNC)
        return Q9X_MODULE_BAD_SYNC;

#if Q9X_CFG_VALIDATE_NATIVE_ADDRESS
    /* Native boot modules must satisfy the target's linked-address policy.
     * Relocatable QXR1 command images are validated by the target loader. */
    if ((read_u16_le(module + Q9X_MH_TYLAN) & 255U) == 1U &&
        read_u32_le(module + 0x48U) != 0x31525851U &&
        !Q9X_NativeModuleAddressValid(module, read_u32_le(module + 0x48U)))
        return Q9X_MODULE_BAD_RELOCATION;
#endif
    module_size = read_u32_le(module + Q9X_MH_SIZE);
    name_offset = read_u32_le(module + Q9X_MH_NAME);
    exec_offset = read_u32_le(module + Q9X_MH_EXEC);
    data_size = read_u32_le(module + Q9X_MH_DATA);
    stack_size = read_u32_le(module + Q9X_MH_STACK);
    idata_offset = read_u32_le(module + Q9X_MH_IDATA);
    idref_offset = read_u32_le(module + Q9X_MH_IDREF);

    if (module_size < Q9X_MODULE_HEADER_SIZE || module_size > available_size)
        return Q9X_MODULE_BAD_SIZE;

    /* The name must start and terminate inside the declared module. */
    if (!range_is_inside(name_offset, 1U, module_size))
        return Q9X_MODULE_BAD_NAME;
    for (i = name_offset; i < module_size && module[i] != 0; ++i) {
        /* scan for the terminator */
    }
    if (i == module_size)
        return Q9X_MODULE_BAD_NAME;

    if (exec_offset >= module_size)
        return Q9X_MODULE_BAD_OFFSET;
    /* Data and stack are run-time memory: only their sum must not wrap. */
    if (stack_size > UINT32_MAX - data_size)
        return Q9X_MODULE_BAD_OFFSET;
    if (idata_offset != 0U && !range_is_inside(idata_offset, 4U, module_size))
        return Q9X_MODULE_BAD_OFFSET;
    if (idref_offset != 0U && !range_is_inside(idref_offset, 4U, module_size))
        return Q9X_MODULE_BAD_OFFSET;
    if (idata_offset != 0U && idref_offset != 0U && idata_offset >= idref_offset)
        return Q9X_MODULE_BAD_OFFSET;

    /* Header parity: the parity word is the one's complement of the XOR
     * of the 43 words before it, so the XOR over all 44 words is $FFFF
     * (checked with existing x86 modules). */
    checksum = 0;
    for (i = 0; i < Q9X_MODULE_HEADER_SIZE; i += 2U)
        checksum ^= read_u16_le(module + i);
    if (checksum != Q9X_MODULE_PARITY_OK)
        return Q9X_MODULE_BAD_PARITY;

    info->size = module_size;
    info->name_offset = name_offset;
    info->exec_offset = exec_offset;
    info->data_size = data_size;
    info->stack_size = stack_size;
    info->idata_offset = idata_offset;
    info->idref_offset = idref_offset;
    info->data_bias = read_u32_le(module + Q9X_MH_DBIAS);
    info->type = (uint16_t)(read_u16_le(module + Q9X_MH_TYLAN) >> 8);
    info->language = (uint16_t)(read_u16_le(module + Q9X_MH_TYLAN) & 0xFFU);
    info->attributes = (uint16_t)(read_u16_le(module + Q9X_MH_ATTREV) >> 8);
    info->revision = (uint16_t)(read_u16_le(module + Q9X_MH_ATTREV) & 0xFFU);
    info->edition = read_u16_le(module + Q9X_MH_EDIT);
    return Q9X_MODULE_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModuleEntry
// Description:  Compute the absolute execution entry of a loaded module.
// Parameter:    const uint8_t *module            raw module bytes
//               uint32_t load_address            address the module is executed at
// Return:       uint32_t                         load_address + header field exec, or 0 when
//                                                module is NULL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ModuleEntry(const uint8_t *module, uint32_t load_address)
{
    if (module == NULL)
        return 0;
    return load_address + read_u32_le(module + Q9X_MH_EXEC);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModuleRequiresRelocation
// Description:  Tell whether a module carries initialized-data or reference tables.
// Parameter:    const Q9X_ModuleInfo *info       decoded header
// Return:       int                              Non-zero when header field idata or header field
//                                                idref is present.
//-------------------------------------------------------------------------------------------------
int Q9X_ModuleRequiresRelocation(const Q9X_ModuleInfo *info)
{
    return info != NULL && (info->idata_offset != 0U || info->idref_offset != 0U);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ApplyRelocations
// Description:  Build the static data area of a module: zero-fill, copy initialized data, then
//               relocate code pointers (load_address) and data pointers (data_address).
// Parameter:    const uint8_t *module            validated module image
//               uint32_t module_size             size of the module image
//               uint8_t *data                    destination data area
//               uint32_t data_size               size of the data area (at least the data size
//                                                in the module header)
//               uint32_t load_address            run address of the module
//               uint32_t data_address            run address of the data area
// Return:       enum Q9X_ModuleError             Q9X_MODULE_OK, Q9X_MODULE_BAD_ARGUMENT or
//                                                Q9X_MODULE_BAD_RELOCATION.
//-------------------------------------------------------------------------------------------------
enum Q9X_ModuleError Q9X_ApplyRelocations(const uint8_t *module,
                                          uint32_t module_size,
                                          uint8_t *data,
                                          uint32_t data_size,
                                          uint32_t load_address,
                                          uint32_t data_address)
{
    Q9X_ModuleInfo info;
    uint32_t cursor;
    uint32_t data_cursor;
    uint32_t zero_size;
    uint32_t init_size;
    uint32_t remainder;

    if (module == NULL || data == NULL)
        return Q9X_MODULE_BAD_ARGUMENT;
    if (Q9X_ValidateModule(module, module_size, &info) != Q9X_MODULE_OK)
        return Q9X_MODULE_BAD_RELOCATION;
    if (info.data_size > data_size)
        return Q9X_MODULE_BAD_RELOCATION;
    if (!Q9X_ModuleRequiresRelocation(&info))
        return Q9X_MODULE_OK;
    if (info.idata_offset == 0U || info.idref_offset == 0U ||
        info.idata_offset >= info.idref_offset)
        return Q9X_MODULE_BAD_RELOCATION;

    /* The initialized-data table holds one zero-fill size, one initialized-data
     * size and one contiguous initialized-data payload. Bit 1 of a size marks a
     * two-byte part, which is handled before the four-byte cursor advance. */
    cursor = info.idata_offset;
    if (!range_is_inside(cursor, 8U, info.idref_offset))
        return Q9X_MODULE_BAD_RELOCATION;
    data_cursor = 0U;

    /* Step 1: leading zero-filled part of the data area. */
    zero_size = read_u32_le(module + cursor);
    cursor += 4U;
    if ((zero_size & 1U) != 0U)
        return Q9X_MODULE_BAD_RELOCATION;
    if ((zero_size & 2U) != 0U) {
        if (!range_is_inside(data_cursor, 2U, data_size))
            return Q9X_MODULE_BAD_RELOCATION;
        memset(data + data_cursor, 0, 2U);
        data_cursor += 2U;
        zero_size -= 2U;
    }
    if (!range_is_inside(data_cursor, zero_size, data_size))
        return Q9X_MODULE_BAD_RELOCATION;
    memset(data + data_cursor, 0, zero_size);
    data_cursor += (zero_size >> 2) << 2;

    /* Step 2: contiguous initialized-data payload. */
    init_size = read_u32_le(module + cursor);
    cursor += 4U;
    if ((init_size & 1U) != 0U)
        return Q9X_MODULE_BAD_RELOCATION;
    if ((init_size & 2U) != 0U) {
        if (!range_is_inside(data_cursor, 2U, data_size) ||
            !range_is_inside(cursor, 2U, info.idref_offset))
            return Q9X_MODULE_BAD_RELOCATION;
        memcpy(data + data_cursor, module + cursor, 2U);
        data_cursor += 2U;
        cursor += 2U;
        init_size -= 2U;
    }
    if (!range_is_inside(cursor, init_size, info.idref_offset) ||
        !range_is_inside(data_cursor, init_size, data_size))
        return Q9X_MODULE_BAD_RELOCATION;
    memcpy(data + data_cursor, module + cursor, init_size);
    data_cursor += (init_size >> 2) << 2;
    cursor += (init_size >> 2) << 2;
    if (cursor != info.idref_offset || data_cursor > info.data_size)
        return Q9X_MODULE_BAD_RELOCATION;

    /* Step 3: zero the rest of the declared data area. */
    remainder = info.data_size - data_cursor;
    if ((remainder & 1U) != 0U)
        return Q9X_MODULE_BAD_RELOCATION;
    if ((remainder & 2U) != 0U) {
        memset(data + data_cursor, 0, 2U);
        data_cursor += 2U;
        remainder -= 2U;
    }
    memset(data + data_cursor, 0, remainder);

    /* Step 4: code-pointer list, then data-pointer list. */
    cursor = info.idref_offset;
    if (!apply_relocation_list(module, module_size, data, data_size,
                               &cursor, load_address) ||
        !apply_relocation_list(module, module_size, data, data_size,
                               &cursor, data_address))
        return Q9X_MODULE_BAD_RELOCATION;
    return Q9X_MODULE_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModuleName
// Description:  Copy the module name into caller storage.
// Parameter:    const uint8_t *module            raw module bytes
//               uint32_t available_size          number of readable bytes at module
//               char *destination                output buffer
//               uint32_t destination_size        size of the output buffer
// Return:       enum Q9X_ModuleError             Q9X_MODULE_OK, a validation error, or
//                                                Q9X_MODULE_BAD_NAME when the name was truncated
//                                                (the buffer is still NUL-terminated).
//-------------------------------------------------------------------------------------------------
enum Q9X_ModuleError Q9X_ModuleName(const uint8_t *module,
                                    uint32_t available_size,
                                    char *destination,
                                    uint32_t destination_size)
{
    Q9X_ModuleInfo info;
    uint32_t i;
    enum Q9X_ModuleError error;

    if (destination == NULL || destination_size == 0U)
        return Q9X_MODULE_BAD_ARGUMENT;
    error = Q9X_ValidateModule(module, available_size, &info);
    if (error != Q9X_MODULE_OK)
        return error;
    for (i = 0; i + 1U < destination_size; ++i) {
        destination[i] = (char)module[info.name_offset + i];
        if (destination[i] == '\0')
            return Q9X_MODULE_OK;
    }
    destination[destination_size - 1U] = '\0';
    return Q9X_MODULE_BAD_NAME;
}
