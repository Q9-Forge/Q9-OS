/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_modcheck.c
 *
 * Description:  Host test of kernel_common: endian helpers, 24-bit module CRC (fixed vectors,
 *               bit-serial reference, sealed 68k and x86/ARM64 style modules, single-bit
 *               errors) and header parity in both byte orders (valid, single-bit error, too
 *               short, NULL, odd length). Built by run_tests.sh as C89 and C11, once with
 *               external linkage and once header-only (Q9K_HEADER_ONLY).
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

#include <stdio.h>
#include <string.h>

#include "q9k_endian.h"
#include "q9k_modcheck.h"

#define HDR_68K          0x30U    /* 68k module header size */
#define HDR_X86          0x58U    /* x86 / ARM64 module header size */
#define MH_SIZE          0x04U    /* header field: module size */
#define MODULE_68K_SIZE  0x60U    /* test module sizes */
#define MODULE_X86_SIZE  0x80U
#define CHECK_VALUE      0x200FA5U /* CRC-24 of "123456789", complemented */
#define RANDOM_BYTES     257U

static unsigned int g_checks;
static unsigned int g_failures;

/*-------------------------------------------------------------------------------------------------
 * Function:     check
 * Description:  Counts one check and reports a failing one.
 * Parameter:    int condition                    non-zero if the check passed
 *               const char *what                 description
 *               int line                         source line
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void check(int condition, const char *what, int line)
{
    ++g_checks;
    if (!condition) {
        ++g_failures;
        printf("FAIL line %d: %s\n", line, what);
    }
}

#define CHECK(cond) check((cond) ? 1 : 0, #cond, __LINE__)

/*-------------------------------------------------------------------------------------------------
 * Function:     reference_crc24
 * Description:  Bit-serial reference of the module CRC, written straight from its definition.
 * Parameter:    uint32_t crc                     accumulator
 *               const uint8_t *data              data
 *               size_t count                     number of bytes
 * Return:       uint32_t                         new accumulator (24 bits)
 *-------------------------------------------------------------------------------------------------
 */
static uint32_t reference_crc24(uint32_t crc, const uint8_t *data, size_t count)
{
    size_t i;
    int bit;

    crc &= Q9K_CRC24_MASK;
    for (i = 0; i < count; ++i) {
        crc ^= (uint32_t)data[i] << 16;
        for (bit = 0; bit < 8; ++bit) {
            if ((crc & 0x00800000U) != 0U)
                crc = ((crc << 1) ^ Q9K_CRC24_POLY) & Q9K_CRC24_MASK;
            else
                crc = (crc << 1) & Q9K_CRC24_MASK;
        }
    }
    return crc;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     next_random
 * Description:  Small linear congruential generator for repeatable test data.
 * Parameter:    uint32_t *state                  generator state
 * Return:       uint8_t                          next byte
 *-------------------------------------------------------------------------------------------------
 */
static uint8_t next_random(uint32_t *state)
{
    *state = *state * 1103515245U + 12345U;
    return (uint8_t)(*state >> 16);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_endian
 * Description:  Reads and writes in both byte orders at aligned and unaligned addresses.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_endian(void)
{
    static const uint8_t pattern[] = { 0x00, 0x12, 0x34, 0x56, 0x78, 0x9A };
    uint8_t buffer[8];

    CHECK(q9k_read_u16_be(pattern + 1) == 0x1234U);
    CHECK(q9k_read_u16_le(pattern + 1) == 0x3412U);
    CHECK(q9k_read_u32_be(pattern + 1) == 0x12345678U);
    CHECK(q9k_read_u32_le(pattern + 1) == 0x78563412U);
    CHECK(q9k_read_u32_be(pattern + 2) == 0x3456789AU);

    memset(buffer, 0xEE, sizeof(buffer));
    q9k_write_u16_be(buffer + 1, 0xA1B2U);
    CHECK(buffer[0] == 0xEEU && buffer[1] == 0xA1U && buffer[2] == 0xB2U && buffer[3] == 0xEEU);
    q9k_write_u16_le(buffer + 1, 0xA1B2U);
    CHECK(buffer[1] == 0xB2U && buffer[2] == 0xA1U);
    q9k_write_u32_be(buffer + 3, 0xCAFEF00DU);
    CHECK(buffer[3] == 0xCAU && buffer[4] == 0xFEU && buffer[5] == 0xF0U && buffer[6] == 0x0DU);
    CHECK(buffer[7] == 0xEEU);
    CHECK(q9k_read_u32_be(buffer + 3) == 0xCAFEF00DU);
    q9k_write_u32_le(buffer + 3, 0xCAFEF00DU);
    CHECK(buffer[3] == 0x0DU && buffer[6] == 0xCAU);
    CHECK(q9k_read_u32_le(buffer + 3) == 0xCAFEF00DU);
    CHECK(q9k_read_u16_be(buffer + 3) == 0x0DF0U);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_crc_vectors
 * Description:  Empty buffer, the standard check string, a published module codeword with its
 *               stored CRC, and the byte-wise form against the bit-serial reference.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_crc_vectors(void)
{
    static const uint8_t digits[] = "123456789";
    static const uint8_t codeword[] = {
        0x87, 0xCD, 0x00, 0x20, 0x00, 0x0D, 0x11, 0x81, 0x08, 0x00, 0x15, 0x00, 0xFA, 0x55, 0x6E,
        0x4D, 0x6F, 0x75, 0x6E, 0xF4, 0x01, 0x11, 0x3F, 0x21, 0x26, 0x5F, 0x10, 0x3F, 0x06, 0x78,
        0x28, 0x72
    };
    uint8_t data[RANDOM_BYTES];
    uint32_t state = 0x51395139U;
    uint32_t crc;
    size_t length;
    size_t split;
    int mismatches = 0;

    /* Empty buffer: the accumulator stays, upper 8 bits are dropped. */
    CHECK(q9k_crc24_update(Q9K_CRC24_START, data, 0U) == Q9K_CRC24_START);
    CHECK(q9k_crc24_update(0xFFFFFFFFU, data, 0U) == Q9K_CRC24_START);
    CHECK(q9k_crc24_update(0x12345678U, data, 0U) == 0x345678U);

    CHECK((q9k_crc24_update(Q9K_CRC24_START, digits, 9U) ^ Q9K_CRC24_MASK) == CHECK_VALUE);
    CHECK(q9k_crc24_update(Q9K_CRC24_START, codeword, sizeof(codeword)) == Q9K_CRC24_RESIDUE);
    CHECK(q9k_crc24_check(codeword, sizeof(codeword)) == Q9K_TRUE);

    /* A 32-bit accumulator with garbage in the top byte behaves like its low 24 bits. */
    CHECK(q9k_crc24_update(0xFFFFFFFFU, digits, 9U) ==
          q9k_crc24_update(Q9K_CRC24_START, digits, 9U));

    for (length = 0; length < sizeof(data); ++length)
        data[length] = next_random(&state);
    for (length = 0; length <= sizeof(data); length += 7U) {
        crc = next_random(&state) | ((uint32_t)next_random(&state) << 8)
            | ((uint32_t)next_random(&state) << 16);
        if (q9k_crc24_update(crc, data, length) != reference_crc24(crc, data, length))
            ++mismatches;
    }
    CHECK(mismatches == 0);

    /* Continuing over several calls equals one call over everything. */
    for (split = 0; split <= sizeof(data); split += 31U) {
        crc = q9k_crc24_update(Q9K_CRC24_START, data, split);
        crc = q9k_crc24_update(crc, data + split, sizeof(data) - split);
        if (crc != q9k_crc24_update(Q9K_CRC24_START, data, sizeof(data)))
            ++mismatches;
    }
    CHECK(mismatches == 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     single_bit_errors_found
 * Description:  Flips every bit of a sealed module once and checks that the given CRC check
 *               rejects every variant.
 * Parameter:    uint8_t *module                  sealed module (restored afterwards)
 *               size_t size                      module size
 *               int word                         non-zero: use q9k_crc24_check_word
 * Return:       int                              1 if every single-bit error was detected
 *-------------------------------------------------------------------------------------------------
 */
static int single_bit_errors_found(uint8_t *module, size_t size, int word)
{
    size_t i;
    int bit;
    int detected = 1;

    for (i = 0; i < size; ++i) {
        for (bit = 0; bit < 8; ++bit) {
            int ok;

            module[i] ^= (uint8_t)(1U << bit);
            ok = word ? q9k_crc24_check_word(module, size) : q9k_crc24_check(module, size);
            module[i] ^= (uint8_t)(1U << bit);
            if (ok)
                detected = 0;
        }
    }
    return detected;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_crc_modules
 * Description:  Seals a 68k style module (three CRC bytes, big-endian header) and an x86/ARM64
 *               style module (four-byte check sequence, little-endian header) and checks them.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_crc_modules(void)
{
    static const uint8_t zero = 0U;
    uint8_t module[MODULE_X86_SIZE + 1U];
    uint8_t *odd = module + 1;       /* deliberately unaligned */
    uint32_t state = 0x00C0FFEEU;
    uint32_t crc;
    size_t i;

    /* 68k: sync $4AFC, big-endian size, parity, CRC in the last three bytes. */
    for (i = 0; i < MODULE_68K_SIZE; ++i)
        odd[i] = next_random(&state);
    q9k_write_u16_be(odd, 0x4AFCU);
    q9k_write_u32_be(odd + MH_SIZE, MODULE_68K_SIZE);
    CHECK(q9k_header_parity_set_be16(odd, HDR_68K) == Q9K_TRUE);
    CHECK(q9k_crc24_store(odd, MODULE_68K_SIZE) == Q9K_TRUE);
    CHECK(q9k_header_parity_ok_be16(odd, HDR_68K) == Q9K_TRUE);
    CHECK(q9k_crc24_check(odd, MODULE_68K_SIZE) == Q9K_TRUE);
    CHECK(q9k_crc24_update(Q9K_CRC24_START, odd, MODULE_68K_SIZE) == Q9K_CRC24_RESIDUE);
    CHECK(single_bit_errors_found(odd, MODULE_68K_SIZE, 0));
    CHECK(q9k_crc24_check(odd, MODULE_68K_SIZE - 1U) == Q9K_FALSE);

    /* x86 / ARM64: zero byte plus CRC; the same result as CRC over size-4 bytes, then over one
     * zero byte, complemented. */
    for (i = 0; i < MODULE_X86_SIZE; ++i)
        odd[i] = next_random(&state);
    q9k_write_u16_le(odd, 0xFF79U);
    q9k_write_u32_le(odd + MH_SIZE, MODULE_X86_SIZE);
    CHECK(q9k_header_parity_set_le16(odd, HDR_X86) == Q9K_TRUE);
    CHECK(q9k_crc24_check_word(odd, MODULE_X86_SIZE) == Q9K_FALSE);
    CHECK(q9k_crc24_store_word(odd, MODULE_X86_SIZE) == Q9K_TRUE);
    CHECK(odd[MODULE_X86_SIZE - 4U] == 0U);
    crc = q9k_crc24_update(Q9K_CRC24_START, odd, MODULE_X86_SIZE - 4U);
    crc = q9k_crc24_update(crc, &zero, 1U) ^ Q9K_CRC24_MASK;
    CHECK(q9k_read_u32_be(odd + MODULE_X86_SIZE - 4U) == crc);
    CHECK(q9k_crc24_check_word(odd, MODULE_X86_SIZE) == Q9K_TRUE);
    CHECK(q9k_crc24_check(odd, MODULE_X86_SIZE) == Q9K_TRUE);
    CHECK(q9k_header_parity_ok_le16(odd, HDR_X86) == Q9K_TRUE);
    CHECK(single_bit_errors_found(odd, MODULE_X86_SIZE, 1));

    /* A non-zero pad byte with an otherwise matching CRC is refused by the word check only. */
    odd[MODULE_X86_SIZE - 4U] = 0x01U;
    CHECK(q9k_crc24_store(odd, MODULE_X86_SIZE) == Q9K_TRUE);
    CHECK(q9k_crc24_check(odd, MODULE_X86_SIZE) == Q9K_TRUE);
    CHECK(q9k_crc24_check_word(odd, MODULE_X86_SIZE) == Q9K_FALSE);

    /* Argument checks. */
    CHECK(q9k_crc24_check(NULL, MODULE_68K_SIZE) == Q9K_FALSE);
    CHECK(q9k_crc24_check(odd, 2U) == Q9K_FALSE);
    CHECK(q9k_crc24_check_word(NULL, MODULE_X86_SIZE) == Q9K_FALSE);
    CHECK(q9k_crc24_check_word(odd, 3U) == Q9K_FALSE);
    CHECK(q9k_crc24_store(NULL, MODULE_68K_SIZE) == Q9K_FALSE);
    CHECK(q9k_crc24_store(odd, 2U) == Q9K_FALSE);
    CHECK(q9k_crc24_store_word(NULL, MODULE_X86_SIZE) == Q9K_FALSE);
    CHECK(q9k_crc24_store_word(odd, 3U) == Q9K_FALSE);
    /* Smallest sealable sizes: only the CRC itself. */
    CHECK(q9k_crc24_store(odd, 3U) == Q9K_TRUE && q9k_crc24_check(odd, 3U) == Q9K_TRUE);
    CHECK(q9k_crc24_store_word(odd, 4U) == Q9K_TRUE && q9k_crc24_check_word(odd, 4U) == Q9K_TRUE);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_parity
 * Description:  Header parity in both byte orders: valid, single-bit error, explicit word value,
 *               too short, NULL and odd length.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_parity(void)
{
    uint8_t header[HDR_X86 + 1U];
    uint8_t *odd = header + 1;       /* deliberately unaligned */
    uint32_t state = 0x0BADF00DU;
    uint16_t expected_be;
    uint16_t expected_le;
    size_t i;
    int bit;
    int detected = 1;

    for (i = 0; i < HDR_X86; ++i)
        odd[i] = next_random(&state);

    /* Big-endian ($30 bytes, 68k). */
    expected_be = 0U;
    for (i = 0; i < HDR_68K - 2U; i += 2U)
        expected_be ^= q9k_read_u16_be(odd + i);
    expected_be = (uint16_t)~expected_be;
    CHECK(q9k_header_parity_set_be16(odd, HDR_68K) == Q9K_TRUE);
    CHECK(q9k_read_u16_be(odd + HDR_68K - 2U) == expected_be);
    CHECK(q9k_header_parity_ok_be16(odd, HDR_68K) == Q9K_TRUE);
    for (i = 0; i < HDR_68K; ++i) {
        for (bit = 0; bit < 8; ++bit) {
            odd[i] ^= (uint8_t)(1U << bit);
            if (q9k_header_parity_ok_be16(odd, HDR_68K))
                detected = 0;
            odd[i] ^= (uint8_t)(1U << bit);
        }
    }
    CHECK(detected);

    /* Little-endian ($58 bytes, x86 / ARM64). */
    expected_le = 0U;
    for (i = 0; i < HDR_X86 - 2U; i += 2U)
        expected_le ^= q9k_read_u16_le(odd + i);
    expected_le = (uint16_t)~expected_le;
    CHECK(q9k_header_parity_set_le16(odd, HDR_X86) == Q9K_TRUE);
    CHECK(q9k_read_u16_le(odd + HDR_X86 - 2U) == expected_le);
    CHECK(q9k_header_parity_ok_le16(odd, HDR_X86) == Q9K_TRUE);
    for (i = 0; i < HDR_X86; ++i) {
        for (bit = 0; bit < 8; ++bit) {
            odd[i] ^= (uint8_t)(1U << bit);
            if (q9k_header_parity_ok_le16(odd, HDR_X86))
                detected = 0;
            odd[i] ^= (uint8_t)(1U << bit);
        }
    }
    CHECK(detected);

    /* A single word is its own parity: $FFFF is valid in both byte orders. */
    odd[0] = 0xFFU;
    odd[1] = 0xFFU;
    CHECK(q9k_header_parity_ok_be16(odd, 2U) == Q9K_TRUE);
    CHECK(q9k_header_parity_ok_le16(odd, 2U) == Q9K_TRUE);
    CHECK(q9k_header_parity_set_be16(odd, 2U) == Q9K_TRUE && q9k_read_u16_be(odd) == 0xFFFFU);

    /* Too short, NULL, odd length: rejected, nothing written. */
    odd[0] = 0x5AU;
    CHECK(q9k_header_parity_ok_be16(odd, 0U) == Q9K_FALSE);
    CHECK(q9k_header_parity_ok_le16(odd, 0U) == Q9K_FALSE);
    CHECK(q9k_header_parity_ok_be16(NULL, HDR_68K) == Q9K_FALSE);
    CHECK(q9k_header_parity_ok_le16(NULL, HDR_X86) == Q9K_FALSE);
    CHECK(q9k_header_parity_ok_be16(odd, HDR_68K - 1U) == Q9K_FALSE);
    CHECK(q9k_header_parity_ok_le16(odd, HDR_X86 - 1U) == Q9K_FALSE);
    CHECK(q9k_header_parity_set_be16(NULL, HDR_68K) == Q9K_FALSE);
    CHECK(q9k_header_parity_set_le16(NULL, HDR_X86) == Q9K_FALSE);
    CHECK(q9k_header_parity_set_be16(odd, 1U) == Q9K_FALSE);
    CHECK(q9k_header_parity_set_le16(odd, 0U) == Q9K_FALSE);
    CHECK(q9k_header_parity_set_le16(odd, 3U) == Q9K_FALSE);
    CHECK(odd[0] == 0x5AU);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     main
 * Description:  Runs every test group.
 * Parameter:    void                             no parameter
 * Return:       int                              0 if every check passed, else 1
 *-------------------------------------------------------------------------------------------------
 */
int main(void)
{
    test_endian();
    test_crc_vectors();
    test_crc_modules();
    test_parity();
    printf("kernel_common (%s): %u/%u checks passed\n",
           Q9K_MODE_HEADER_ONLY ? "header-only" : "external", g_checks - g_failures, g_checks);
    return g_failures == 0U ? 0 : 1;
}
