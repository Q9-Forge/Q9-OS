/*-------------------------------------------------------------------------------------------------
 * File:         q9k_modcheck.c
 *
 * Description:  24-bit module CRC and 16-bit header parity of Q9-System modules (see
 *               q9k_modcheck.h). Compiled once per program, or pulled in by the header in
 *               header-only mode (Q9K_HEADER_ONLY, see q9k_base.h).
 * Owner:        afoe / gud
 * Version:      0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 * 26-12-06| 0.11| Avoid size_t overflow in q9k_header_xor loop bound                       | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include "q9k_modcheck.h"
#include "q9k_endian.h"

#ifndef Q9K_MODCHECK_C
#define Q9K_MODCHECK_C

/* Byte-wise CRC step: bits of the folded byte that feed the polynomial terms. */
#define Q9K_CRC24_TOP_BIT     0x80U   /* x^23 term in the high CRC byte */
#define Q9K_CRC24_LOW_TERMS   0x21U   /* x^5 and x^0 terms in the low CRC byte */

/* Byte order of the header words for q9k_header_xor. */
#define Q9K_ORDER_BE 0
#define Q9K_ORDER_LE 1

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_crc24_update
 * Description:  Continues a 24-bit module CRC over count bytes. Byte-wise form without a table:
 *               one step per byte instead of eight bit steps, the same result as the bit-serial
 *               definition (checked by the kernel_common host test).
 * Parameter:    uint32_t crc                     accumulator (low 24 bits used; Q9K_CRC24_START
 *                                                for a new module)
 *               const uint8_t *data              first byte; count bytes must be readable
 *               size_t count                     number of bytes (0: crc returned unchanged)
 * Return:       uint32_t                         new accumulator (24 bits)
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_crc24_update(uint32_t crc, const uint8_t *data, size_t count)
{
    uint32_t high = (crc >> 16) & 0xFFU;
    uint32_t mid = (crc >> 8) & 0xFFU;
    uint32_t low = crc & 0xFFU;
    size_t i;

    for (i = 0; i < count; ++i) {
        uint32_t fold = ((uint32_t)data[i] ^ high) & 0xFFU;

        high = mid;
        mid = low ^ (fold >> 7) ^ (fold >> 2);
        low = ((fold << 1) ^ (fold << 6)) & 0xFFU;
        /* Bit 7 of the prefix XOR is the parity of all fold bits. */
        fold ^= (fold << 1) & 0xFFU;
        fold ^= (fold << 2) & 0xFFU;
        fold ^= (fold << 4) & 0xFFU;
        if ((fold & Q9K_CRC24_TOP_BIT) != 0U) {
            high ^= Q9K_CRC24_TOP_BIT;
            low ^= Q9K_CRC24_LOW_TERMS;
        }
    }
    return (high << 16) | (mid << 8) | low;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_crc24_check
 * Description:  Checks the CRC of a module that ends in three CRC bytes (68k): the CRC over all
 *               bytes including the stored CRC must leave Q9K_CRC24_RESIDUE.
 * Parameter:    const uint8_t *module            module (any alignment)
 *               size_t size                      module size in bytes
 * Return:       int                              Q9K_TRUE if valid, Q9K_FALSE if not, if module
 *                                                is NULL or size is below three bytes
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_crc24_check(const uint8_t *module, size_t size)
{
    if (module == NULL || size < Q9K_CRC24_BYTES)
        return Q9K_FALSE;
    return (q9k_crc24_update(Q9K_CRC24_START, module, size) == Q9K_CRC24_RESIDUE)
        ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_crc24_check_word
 * Description:  Checks the CRC of a module that ends in the four-byte check sequence (x86,
 *               ARM64): the first of the four bytes must be zero, then as q9k_crc24_check.
 * Parameter:    const uint8_t *module            module (any alignment)
 *               size_t size                      module size in bytes
 * Return:       int                              Q9K_TRUE if valid, Q9K_FALSE if not, if module
 *                                                is NULL or size is below four bytes
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_crc24_check_word(const uint8_t *module, size_t size)
{
    if (module == NULL || size < Q9K_CRC24_WORD_BYTES)
        return Q9K_FALSE;
    if (module[size - Q9K_CRC24_WORD_BYTES] != 0U)
        return Q9K_FALSE;
    return q9k_crc24_check(module, size);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_crc24_store
 * Description:  Seals a module that ends in three CRC bytes: computes the CRC over all bytes
 *               before them and stores it complemented, high byte first. Afterwards
 *               q9k_crc24_check succeeds. The header parity must be set before.
 * Parameter:    uint8_t *module                  module (any alignment)
 *               size_t size                      module size in bytes
 * Return:       int                              Q9K_TRUE if stored, Q9K_FALSE if module is NULL
 *                                                or size is below three bytes
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_crc24_store(uint8_t *module, size_t size)
{
    uint32_t crc;
    uint8_t *tail;

    if (module == NULL || size < Q9K_CRC24_BYTES)
        return Q9K_FALSE;
    tail = module + (size - Q9K_CRC24_BYTES);
    crc = q9k_crc24_update(Q9K_CRC24_START, module, size - Q9K_CRC24_BYTES) ^ Q9K_CRC24_MASK;
    tail[0] = (uint8_t)(crc >> 16);
    tail[1] = (uint8_t)(crc >> 8);
    tail[2] = (uint8_t)crc;
    return Q9K_TRUE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_crc24_store_word
 * Description:  Seals a module that ends in the four-byte check sequence: clears the first of
 *               the four bytes, then as q9k_crc24_store. Afterwards q9k_crc24_check_word
 *               succeeds.
 * Parameter:    uint8_t *module                  module (any alignment)
 *               size_t size                      module size in bytes
 * Return:       int                              Q9K_TRUE if stored, Q9K_FALSE if module is NULL
 *                                                or size is below four bytes
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_crc24_store_word(uint8_t *module, size_t size)
{
    if (module == NULL || size < Q9K_CRC24_WORD_BYTES)
        return Q9K_FALSE;
    module[size - Q9K_CRC24_WORD_BYTES] = 0U;
    return q9k_crc24_store(module, size);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_header_xor
 * Description:  XOR of the 16-bit words in the first length bytes of a header.
 * Parameter:    const uint8_t *header            header (any alignment)
 *               size_t length                    bytes to fold (even)
 *               int order                        Q9K_ORDER_BE or Q9K_ORDER_LE
 * Return:       uint16_t                         XOR of the words
 *-------------------------------------------------------------------------------------------------
 */
Q9K_PRIVATE uint16_t q9k_header_xor(const uint8_t *header, size_t length, int order)
{
    uint16_t sum = 0U;
    size_t i;

    if (length < 2U)
        return 0U;
    for (i = 0U; i < length - 1U; i += 2U) {
        if (order == Q9K_ORDER_BE)
            sum ^= q9k_read_u16_be(header + i);
        else
            sum ^= q9k_read_u16_le(header + i);
    }
    return sum;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_header_length_ok
 * Description:  Argument check shared by the parity functions.
 * Parameter:    const uint8_t *header            header
 *               size_t length                    header length in bytes
 * Return:       int                              Q9K_TRUE if header is not NULL and length is
 *                                                even and at least one word
 *-------------------------------------------------------------------------------------------------
 */
Q9K_PRIVATE int q9k_header_length_ok(const uint8_t *header, size_t length)
{
    return (header != NULL && length >= 2U && (length & 1U) == 0U) ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_header_parity_ok_be16
 * Description:  Checks the parity of a header of big-endian words (68k): the XOR of all words
 *               must be Q9K_PARITY_OK.
 * Parameter:    const uint8_t *header            header (any alignment)
 *               size_t length                    header length in bytes (68k: $30)
 * Return:       int                              Q9K_TRUE if valid, Q9K_FALSE if not, if header
 *                                                is NULL, or length is odd or below two bytes
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_header_parity_ok_be16(const uint8_t *header, size_t length)
{
    if (!q9k_header_length_ok(header, length))
        return Q9K_FALSE;
    return (q9k_header_xor(header, length, Q9K_ORDER_BE) == Q9K_PARITY_OK)
        ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_header_parity_ok_le16
 * Description:  Checks the parity of a header of little-endian words (x86, ARM64): the XOR of
 *               all words must be Q9K_PARITY_OK.
 * Parameter:    const uint8_t *header            header (any alignment)
 *               size_t length                    header length in bytes (x86, ARM64: $58)
 * Return:       int                              Q9K_TRUE if valid, Q9K_FALSE if not, if header
 *                                                is NULL, or length is odd or below two bytes
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_header_parity_ok_le16(const uint8_t *header, size_t length)
{
    if (!q9k_header_length_ok(header, length))
        return Q9K_FALSE;
    return (q9k_header_xor(header, length, Q9K_ORDER_LE) == Q9K_PARITY_OK)
        ? Q9K_TRUE : Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_header_parity_set_be16
 * Description:  Sets the parity word (the last big-endian word of the header) to the complement
 *               of the XOR of all words before it.
 * Parameter:    uint8_t *header                  header (any alignment)
 *               size_t length                    header length in bytes, parity word included
 * Return:       int                              Q9K_TRUE if set, Q9K_FALSE if header is NULL, or
 *                                                length is odd or below two bytes
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_header_parity_set_be16(uint8_t *header, size_t length)
{
    if (!q9k_header_length_ok(header, length))
        return Q9K_FALSE;
    q9k_write_u16_be(header + (length - 2U),
                     (uint16_t)~q9k_header_xor(header, length - 2U, Q9K_ORDER_BE));
    return Q9K_TRUE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_header_parity_set_le16
 * Description:  Sets the parity word (the last little-endian word of the header) to the
 *               complement of the XOR of all words before it.
 * Parameter:    uint8_t *header                  header (any alignment)
 *               size_t length                    header length in bytes, parity word included
 * Return:       int                              Q9K_TRUE if set, Q9K_FALSE if header is NULL, or
 *                                                length is odd or below two bytes
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API int q9k_header_parity_set_le16(uint8_t *header, size_t length)
{
    if (!q9k_header_length_ok(header, length))
        return Q9K_FALSE;
    q9k_write_u16_le(header + (length - 2U),
                     (uint16_t)~q9k_header_xor(header, length - 2U, Q9K_ORDER_LE));
    return Q9K_TRUE;
}

#endif /* Q9K_MODCHECK_C */
