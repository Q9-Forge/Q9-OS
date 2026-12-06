/*-------------------------------------------------------------------------------------------------
 * File:         q9k_endian.c
 *
 * Description:  Byte-wise big-endian and little-endian access to 16- and 32-bit values (see
 *               q9k_endian.h). Compiled once per program, or pulled in by the header in
 *               header-only mode (Q9K_HEADER_ONLY, see q9k_base.h).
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

#include "q9k_endian.h"

#ifndef Q9K_ENDIAN_C
#define Q9K_ENDIAN_C

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_read_u16_be
 * Description:  Reads a big-endian 16-bit value.
 * Parameter:    const uint8_t *p                 first byte (any alignment)
 * Return:       uint16_t                         value
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint16_t q9k_read_u16_be(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_read_u16_le
 * Description:  Reads a little-endian 16-bit value.
 * Parameter:    const uint8_t *p                 first byte (any alignment)
 * Return:       uint16_t                         value
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint16_t q9k_read_u16_le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_read_u32_be
 * Description:  Reads a big-endian 32-bit value.
 * Parameter:    const uint8_t *p                 first byte (any alignment)
 * Return:       uint32_t                         value
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_read_u32_be(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24)
         | ((uint32_t)p[1] << 16)
         | ((uint32_t)p[2] << 8)
         | (uint32_t)p[3];
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_read_u32_le
 * Description:  Reads a little-endian 32-bit value.
 * Parameter:    const uint8_t *p                 first byte (any alignment)
 * Return:       uint32_t                         value
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_read_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_write_u16_be
 * Description:  Writes a 16-bit value big-endian.
 * Parameter:    uint8_t *p                       first byte (any alignment)
 *               uint16_t value                   value
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API void q9k_write_u16_be(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_write_u16_le
 * Description:  Writes a 16-bit value little-endian.
 * Parameter:    uint8_t *p                       first byte (any alignment)
 *               uint16_t value                   value
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API void q9k_write_u16_le(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_write_u32_be
 * Description:  Writes a 32-bit value big-endian.
 * Parameter:    uint8_t *p                       first byte (any alignment)
 *               uint32_t value                   value
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API void q9k_write_u32_be(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_write_u32_le
 * Description:  Writes a 32-bit value little-endian.
 * Parameter:    uint8_t *p                       first byte (any alignment)
 *               uint32_t value                   value
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API void q9k_write_u32_le(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

#endif /* Q9K_ENDIAN_C */
