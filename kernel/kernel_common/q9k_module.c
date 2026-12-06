/*-------------------------------------------------------------------------------------------------
 * File:         q9k_module.c
 *
 * Description:  Bounds-checked little-endian Q9-System module header validation and
 *               initialized-data relocation (see q9k_module.h). Uses q9k_endian, q9k_modcheck
 *               and q9k_string with no host library dependencies.
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include "q9k_module.h"
#include "q9k_endian.h"
#include "q9k_modcheck.h"
#include "q9k_string.h"

#ifndef Q9K_MODULE_C
#define Q9K_MODULE_C

#define Q9K_MODULE_U32_MAX 0xFFFFFFFFU

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_module_range_inside
 * Description:  Checks whether [offset, offset + length) lies inside [0, size).
 * Parameter:    uint32_t offset                  start offset
 *               uint32_t length                  length in bytes
 *               uint32_t size                    upper bound in bytes
 * Return:       int                              Q9K_TRUE if inside, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------
 */
Q9K_PRIVATE int q9k_module_range_inside(uint32_t offset, uint32_t length, uint32_t size)
{
    return (offset <= size && length <= size - offset) ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_module_apply_relocs
 * Description:  Walks one terminated list of {high_word, count, offsets...} blocks and adds base
 *               to every referenced 32-bit little-endian value in the data area.
 * Parameter:    const uint8_t *module            module image holding the list
 *               uint32_t module_size             size of the module image
 *               uint8_t *data                    static data area to patch
 *               uint32_t data_size               size of the data area
 *               uint32_t *cursor                 in: list start offset, out: offset after list
 *               uint32_t base                    base address added to each referenced word
 * Return:       int                              Q9K_TRUE on success, Q9K_FALSE on bounds error
 *-------------------------------------------------------------------------------------------------
 */
Q9K_PRIVATE int q9k_module_apply_relocs(const uint8_t *module,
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

        if (!q9k_module_range_inside(*cursor, 4U, module_size))
            return Q9K_FALSE;
        high = q9k_read_u16_le(module + *cursor);
        count = q9k_read_u16_le(module + *cursor + 2U);
        *cursor += 4U;
        if (count == 0U)
            return Q9K_TRUE;
        if (count > (module_size - *cursor) / 2U)
            return Q9K_FALSE;
        for (i = 0U; i < count; ++i) {
            uint32_t offset = ((uint32_t)high << 16) + q9k_read_u16_le(module + *cursor);
            uint32_t old_value;

            *cursor += 2U;
            if (!q9k_module_range_inside(offset, 4U, data_size))
                return Q9K_FALSE;
            old_value = q9k_read_u32_le(data + offset);
            q9k_write_u32_le(data + offset, old_value + base);
        }
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_module_validate
 * Description:  Checks sync word, size, NUL-terminated name, entry/table offsets and header
 *               parity of a little-endian module and decodes the header fields.
 * Parameter:    const uint8_t *module            raw module bytes (any alignment)
 *               uint32_t available_size          readable bytes at module
 *               Q9K_ModuleInfo *info             receives decoded header on success
 * Return:       enum Q9K_ModuleError             Q9K_MODULE_OK or first failing check
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API enum Q9K_ModuleError q9k_module_validate(const uint8_t *module,
                                                 uint32_t available_size,
                                                 Q9K_ModuleInfo *info)
{
    uint32_t module_size;
    uint32_t name_offset;
    uint32_t exec_offset;
    uint32_t data_size;
    uint32_t stack_size;
    uint32_t idata_offset;
    uint32_t idref_offset;
    uint32_t i;

    if (module == NULL || info == NULL)
        return Q9K_MODULE_BAD_ARGUMENT;
    if (available_size < Q9K_MODULE_HEADER_SIZE)
        return Q9K_MODULE_TOO_SMALL;
    if (q9k_read_u16_le(module + Q9K_MH_SYNC) != Q9K_MODULE_SYNC)
        return Q9K_MODULE_BAD_SYNC;

    module_size = q9k_read_u32_le(module + Q9K_MH_SIZE);
    name_offset = q9k_read_u32_le(module + Q9K_MH_NAME);
    exec_offset = q9k_read_u32_le(module + Q9K_MH_EXEC);
    data_size = q9k_read_u32_le(module + Q9K_MH_DATA);
    stack_size = q9k_read_u32_le(module + Q9K_MH_STACK);
    idata_offset = q9k_read_u32_le(module + Q9K_MH_IDATA);
    idref_offset = q9k_read_u32_le(module + Q9K_MH_IDREF);

    if (module_size < Q9K_MODULE_HEADER_SIZE || module_size > available_size)
        return Q9K_MODULE_BAD_SIZE;

    /* The name must start and terminate inside the declared module. */
    if (!q9k_module_range_inside(name_offset, 1U, module_size))
        return Q9K_MODULE_BAD_NAME;
    for (i = name_offset; i < module_size && module[i] != 0U; ++i) {
        /* scan for NUL terminator */
    }
    if (i == module_size)
        return Q9K_MODULE_BAD_NAME;

    if (exec_offset >= module_size)
        return Q9K_MODULE_BAD_OFFSET;
    if (stack_size > Q9K_MODULE_U32_MAX - data_size)
        return Q9K_MODULE_BAD_OFFSET;
    if (idata_offset != 0U && !q9k_module_range_inside(idata_offset, 4U, module_size))
        return Q9K_MODULE_BAD_OFFSET;
    if (idref_offset != 0U && !q9k_module_range_inside(idref_offset, 4U, module_size))
        return Q9K_MODULE_BAD_OFFSET;
    if (idata_offset != 0U && idref_offset != 0U && idata_offset >= idref_offset)
        return Q9K_MODULE_BAD_OFFSET;

    if (!q9k_header_parity_ok_le16(module, Q9K_MODULE_HEADER_SIZE))
        return Q9K_MODULE_BAD_PARITY;

    info->size = module_size;
    info->name_offset = name_offset;
    info->exec_offset = exec_offset;
    info->data_size = data_size;
    info->stack_size = stack_size;
    info->idata_offset = idata_offset;
    info->idref_offset = idref_offset;
    info->data_bias = q9k_read_u32_le(module + Q9K_MH_DBIAS);
    info->type = (uint16_t)(q9k_read_u16_le(module + Q9K_MH_TYLAN) >> 8);
    info->language = (uint16_t)(q9k_read_u16_le(module + Q9K_MH_TYLAN) & 0xFFU);
    info->attributes = (uint16_t)(q9k_read_u16_le(module + Q9K_MH_ATTREV) >> 8);
    info->revision = (uint16_t)(q9k_read_u16_le(module + Q9K_MH_ATTREV) & 0xFFU);
    info->edition = q9k_read_u16_le(module + Q9K_MH_EDIT);
    return Q9K_MODULE_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_module_entry
 * Description:  Computes the absolute execution entry address of a validated module.
 * Parameter:    const uint8_t *module            raw module bytes
 *               uint32_t load_address            load address of the module header
 * Return:       uint32_t                         load_address + exec_offset, or 0 if NULL
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_module_entry(const uint8_t *module, uint32_t load_address)
{
    if (module == NULL)
        return 0U;
    return load_address + q9k_read_u32_le(module + Q9K_MH_EXEC);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_module_requires_relocation
 * Description:  Reports whether a module carries initialized-data or reference tables.
 * Parameter:    const Q9K_ModuleInfo *info       decoded header
 * Return:       int                              Q9K_TRUE if idata or idref is non-zero
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_module_requires_relocation(const Q9K_ModuleInfo *info)
{
    if (info == NULL)
        return Q9K_FALSE;
    return (info->idata_offset != 0U || info->idref_offset != 0U) ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_module_init_data
 * Description:  Initializes the static data area from the initialized-data table and applies
 *               the code-pointer and data-pointer relocation lists.
 * Parameter:    const uint8_t *module            raw module bytes
 *               uint32_t module_size             readable bytes at module
 *               uint8_t *data                    target static data buffer
 *               uint32_t data_size               size of data buffer in bytes
 *               uint32_t load_address            base added to code pointers
 *               uint32_t data_address            base added to data pointers
 * Return:       enum Q9K_ModuleError             Q9K_MODULE_OK, BAD_ARGUMENT or BAD_RELOCATION
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API enum Q9K_ModuleError q9k_module_init_data(const uint8_t *module,
                                                  uint32_t module_size,
                                                  uint8_t *data,
                                                  uint32_t data_size,
                                                  uint32_t load_address,
                                                  uint32_t data_address)
{
    Q9K_ModuleInfo info;
    uint32_t cursor;
    uint32_t data_cursor;
    uint32_t zero_size;
    uint32_t init_size;
    uint32_t remainder;

    if (module == NULL || data == NULL)
        return Q9K_MODULE_BAD_ARGUMENT;
    if (q9k_module_validate(module, module_size, &info) != Q9K_MODULE_OK)
        return Q9K_MODULE_BAD_RELOCATION;
    if (info.data_size > data_size)
        return Q9K_MODULE_BAD_RELOCATION;
    if (!q9k_module_requires_relocation(&info))
        return Q9K_MODULE_OK;
    if (info.idata_offset == 0U || info.idref_offset == 0U ||
        info.idata_offset >= info.idref_offset)
        return Q9K_MODULE_BAD_RELOCATION;

    cursor = info.idata_offset;
    if (!q9k_module_range_inside(cursor, 8U, info.idref_offset))
        return Q9K_MODULE_BAD_RELOCATION;
    data_cursor = 0U;

    /* Step 1: leading zero-filled part of the data area. */
    zero_size = q9k_read_u32_le(module + cursor);
    cursor += 4U;
    if ((zero_size & 1U) != 0U)
        return Q9K_MODULE_BAD_RELOCATION;
    if ((zero_size & 2U) != 0U) {
        if (!q9k_module_range_inside(data_cursor, 2U, data_size))
            return Q9K_MODULE_BAD_RELOCATION;
        q9k_memset(data + data_cursor, 0, 2U);
        data_cursor += 2U;
        zero_size -= 2U;
    }
    if (!q9k_module_range_inside(data_cursor, zero_size, data_size))
        return Q9K_MODULE_BAD_RELOCATION;
    q9k_memset(data + data_cursor, 0, (size_t)zero_size);
    data_cursor += (zero_size >> 2) << 2;

    /* Step 2: contiguous initialized-data payload. */
    init_size = q9k_read_u32_le(module + cursor);
    cursor += 4U;
    if ((init_size & 1U) != 0U)
        return Q9K_MODULE_BAD_RELOCATION;
    if ((init_size & 2U) != 0U) {
        if (!q9k_module_range_inside(data_cursor, 2U, data_size) ||
            !q9k_module_range_inside(cursor, 2U, info.idref_offset))
            return Q9K_MODULE_BAD_RELOCATION;
        q9k_memcpy(data + data_cursor, module + cursor, 2U);
        data_cursor += 2U;
        cursor += 2U;
        init_size -= 2U;
    }
    if (!q9k_module_range_inside(cursor, init_size, info.idref_offset) ||
        !q9k_module_range_inside(data_cursor, init_size, data_size))
        return Q9K_MODULE_BAD_RELOCATION;
    q9k_memcpy(data + data_cursor, module + cursor, (size_t)init_size);
    data_cursor += (init_size >> 2) << 2;
    cursor += (init_size >> 2) << 2;
    if (cursor != info.idref_offset || data_cursor > info.data_size)
        return Q9K_MODULE_BAD_RELOCATION;

    /* Step 3: zero the rest of the declared data area. */
    remainder = info.data_size - data_cursor;
    if ((remainder & 1U) != 0U)
        return Q9K_MODULE_BAD_RELOCATION;
    if ((remainder & 2U) != 0U) {
        q9k_memset(data + data_cursor, 0, 2U);
        data_cursor += 2U;
        remainder -= 2U;
    }
    q9k_memset(data + data_cursor, 0, (size_t)remainder);

    /* Step 4: code-pointer list, then data-pointer list. */
    cursor = info.idref_offset;
    if (!q9k_module_apply_relocs(module, module_size, data, data_size, &cursor, load_address) ||
        !q9k_module_apply_relocs(module, module_size, data, data_size, &cursor, data_address))
        return Q9K_MODULE_BAD_RELOCATION;
    return Q9K_MODULE_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_module_name
 * Description:  Copies the module name into caller storage (always NUL-terminated on non-empty
 *               buffer).
 * Parameter:    const uint8_t *module            raw module bytes
 *               uint32_t available_size          readable bytes at module
 *               char *destination                output buffer
 *               uint32_t destination_size        output buffer size in bytes
 * Return:       enum Q9K_ModuleError             Q9K_MODULE_OK, a validation error, or
 *                                                Q9K_MODULE_BAD_NAME on truncation
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API enum Q9K_ModuleError q9k_module_name(const uint8_t *module,
                                             uint32_t available_size,
                                             char *destination,
                                             uint32_t destination_size)
{
    Q9K_ModuleInfo info;
    uint32_t i;
    enum Q9K_ModuleError error;

    if (destination == NULL || destination_size == 0U)
        return Q9K_MODULE_BAD_ARGUMENT;
    error = q9k_module_validate(module, available_size, &info);
    if (error != Q9K_MODULE_OK)
        return error;
    for (i = 0U; i + 1U < destination_size; ++i) {
        destination[i] = (char)module[info.name_offset + i];
        if (destination[i] == '\0')
            return Q9K_MODULE_OK;
    }
    destination[destination_size - 1U] = '\0';
    return Q9K_MODULE_BAD_NAME;
}

#endif /* Q9K_MODULE_C */
