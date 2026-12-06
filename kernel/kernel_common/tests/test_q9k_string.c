/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_string.c
 *
 * Description:  Host test of kernel_common string and memory primitives: q9k_memcpy, q9k_memmove
 *               (including overlapping ranges), q9k_memset, q9k_memcmp, q9k_strlen, q9k_strnlen,
 *               q9k_strcmp, q9k_strncmp, q9k_strncpy, ASCII case folding, boundary characters
 *               and Q9-System module name matching (NUL and bit-7 terminated).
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

#include "q9k_string.h"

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
 * Function:     test_memory
 * Description:  Tests q9k_memcpy, q9k_memmove, q9k_memset and q9k_memcmp including overlaps,
 *               zero length, NULL safety and unsigned byte ordering.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_memory(void)
{
    uint8_t buf[16];
    uint8_t src[8];
    static const uint8_t hi_lo_a[2] = { 0x7FU, 0x00U };
    static const uint8_t hi_lo_b[2] = { 0x80U, 0x00U };
    size_t i;

    for (i = 0U; i < sizeof(src); ++i)
        src[i] = (uint8_t)(0x10U + i);

    /* q9k_memset: guard bytes untouched, low 8 bits used, count == 0 and NULL safe. */
    CHECK(q9k_memset(buf, 0xAA, sizeof(buf)) == buf);
    CHECK(buf[0] == 0xAAU && buf[15] == 0xAAU);
    CHECK(q9k_memset(buf + 1, 0x155, 6U) == buf + 1);
    CHECK(buf[0] == 0xAAU && buf[1] == 0x55U && buf[6] == 0x55U && buf[7] == 0xAAU);
    CHECK(q9k_memset(buf, 0x00, 0U) == buf && buf[0] == 0xAAU);
    CHECK(q9k_memset(NULL, 0x00, 0U) == NULL);

    /* q9k_memcpy: unaligned copy, count == 0 and NULL safe. */
    CHECK(q9k_memcpy(buf + 3, src, sizeof(src)) == buf + 3);
    CHECK(buf[2] == 0x55U && buf[3] == 0x10U && buf[10] == 0x17U && buf[11] == 0xAAU);
    CHECK(q9k_memcpy(buf + 3, src, 0U) == buf + 3);
    CHECK(q9k_memcpy(NULL, src, 0U) == NULL);
    CHECK(q9k_memcpy(buf, NULL, 0U) == buf);

    /* q9k_memmove: overlapping dst > src (copy backwards). */
    for (i = 0U; i < 10U; ++i)
        buf[i] = (uint8_t)('0' + i);
    CHECK(q9k_memmove(buf + 2, buf, 6U) == buf + 2);
    CHECK(q9k_memcmp(buf, "0101234589", 10U) == 0);

    /* q9k_memmove: overlapping dst < src (copy forwards). */
    for (i = 0U; i < 10U; ++i)
        buf[i] = (uint8_t)('0' + i);
    CHECK(q9k_memmove(buf, buf + 2, 6U) == buf);
    CHECK(q9k_memcmp(buf, "2345676789", 10U) == 0);

    /* q9k_memmove: same pointer and zero length. */
    CHECK(q9k_memmove(buf, buf, 10U) == buf);
    CHECK(q9k_memmove(buf + 1, buf, 0U) == buf + 1);
    CHECK(q9k_memmove(NULL, buf, 0U) == NULL);

    /* q9k_memcmp: unsigned comparison (0x7F < 0x80), zero length, equality. */
    CHECK(q9k_memcmp(hi_lo_a, hi_lo_b, 2U) < 0);
    CHECK(q9k_memcmp(hi_lo_b, hi_lo_a, 2U) > 0);
    CHECK(q9k_memcmp(hi_lo_a, hi_lo_b, 0U) == 0);
    CHECK(q9k_memcmp(hi_lo_a, hi_lo_a, 2U) == 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_strings
 * Description:  Tests q9k_strlen, q9k_strnlen, q9k_strcmp, q9k_strncmp and q9k_strncpy.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_strings(void)
{
    char dst[8];
    static const char hi_str[] = { (char)0x80, '\0' };
    static const char lo_str[] = { (char)0x7F, '\0' };

    CHECK(q9k_strlen("") == 0U);
    CHECK(q9k_strlen("q9kernel") == 8U);
    CHECK(q9k_strlen(NULL) == 0U);

    CHECK(q9k_strnlen("q9kernel", 0U) == 0U);
    CHECK(q9k_strnlen("q9kernel", 4U) == 4U);
    CHECK(q9k_strnlen("q9kernel", 8U) == 8U);
    CHECK(q9k_strnlen("q9kernel", 20U) == 8U);
    CHECK(q9k_strnlen("", 5U) == 0U);
    CHECK(q9k_strnlen(NULL, 5U) == 0U);

    CHECK(q9k_strcmp("", "") == 0);
    CHECK(q9k_strcmp("abc", "abc") == 0);
    CHECK(q9k_strcmp("abc", "abd") < 0);
    CHECK(q9k_strcmp("abd", "abc") > 0);
    CHECK(q9k_strcmp("ab", "abc") < 0);
    CHECK(q9k_strcmp(lo_str, hi_str) < 0);

    CHECK(q9k_strncmp("abc", "abd", 0U) == 0);
    CHECK(q9k_strncmp("abc", "abd", 2U) == 0);
    CHECK(q9k_strncmp("abc", "abd", 3U) < 0);
    CHECK(q9k_strncmp("ab", "ab", 10U) == 0);
    CHECK(q9k_strncmp("ab", "abc", 3U) < 0);

    q9k_memset(dst, 'X', sizeof(dst));
    CHECK(q9k_strncpy(dst, "hi", 5U) == dst);
    CHECK(dst[0] == 'h' && dst[1] == 'i' && dst[2] == '\0' && dst[3] == '\0' && dst[4] == '\0');
    CHECK(dst[5] == 'X');
    CHECK(q9k_strncpy(dst, "abcdef", 3U) == dst);
    CHECK(dst[0] == 'a' && dst[1] == 'b' && dst[2] == 'c' && dst[3] == '\0');
    CHECK(q9k_strncpy(dst, "zzzz", 0U) == dst && dst[0] == 'a');
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_case_and_modnames
 * Description:  Tests ASCII case folding (including boundary bytes 'A'-1, 'Z'+1, 0x80..0xFF),
 *               case-insensitive compares and Q9-System NUL/bit-7 module name matching.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_case_and_modnames(void)
{
    static const uint8_t hb_dd[] = { 'd', (uint8_t)('d' | 0x80U) };
    static const uint8_t hb_sysgo[] = { 'S', 'y', 's', 'G', (uint8_t)('o' | 0x80U) };
    static const uint8_t nul_init[] = { 'I', 'n', 'i', 't', 0U };
    static const uint8_t non_term[] = { 'I', 'n', 'i', 't' };
    static const char high_a[] = { (char)0xC1, '\0' };
    static const char high_b[] = { (char)0xE1, '\0' };
    unsigned int b;
    int range_ok = 1;

    /* Boundary bytes around 'A'..'Z' and 0x80..0xFF must not be altered. */
    CHECK(q9k_tolower_ascii((uint8_t)('A' - 1)) == (uint8_t)'@');
    CHECK(q9k_tolower_ascii((uint8_t)'A') == (uint8_t)'a');
    CHECK(q9k_tolower_ascii((uint8_t)'Z') == (uint8_t)'z');
    CHECK(q9k_tolower_ascii((uint8_t)('Z' + 1)) == (uint8_t)'[');
    CHECK(q9k_tolower_ascii((uint8_t)('a' - 1)) == (uint8_t)'`');
    CHECK(q9k_tolower_ascii((uint8_t)('z' + 1)) == (uint8_t)'{');
    for (b = 0x80U; b <= 0xFFU; ++b) {
        if (q9k_tolower_ascii((uint8_t)b) != (uint8_t)b)
            range_ok = 0;
    }
    CHECK(range_ok);

    /* Case-insensitive ASCII comparisons. */
    CHECK(q9k_strcasecmp_ascii("SysGo", "sysgo") == 0);
    CHECK(q9k_strcasecmp_ascii("Q9_MOD.1$", "q9_mod.1$") == 0);
    CHECK(q9k_strcasecmp_ascii("@[", "@[") == 0);
    CHECK(q9k_strcasecmp_ascii("abc", "ABD") < 0);
    CHECK(q9k_strcasecmp_ascii("ABD", "abc") > 0);
    CHECK(q9k_strcasecmp_ascii("ab", "abc") < 0);
    CHECK(q9k_strcasecmp_ascii(high_a, high_b) < 0);
    CHECK(q9k_strncasecmp_ascii("SysGo", "SYSxx", 3U) == 0);
    CHECK(q9k_strncasecmp_ascii("SysGo", "SYSxx", 4U) < 0);
    CHECK(q9k_strncasecmp_ascii("SysGo", "other", 0U) == 0);

    /* Allowed module name characters. */
    CHECK(q9k_is_modname_char((uint8_t)'0') == Q9K_TRUE);
    CHECK(q9k_is_modname_char((uint8_t)'9') == Q9K_TRUE);
    CHECK(q9k_is_modname_char((uint8_t)'A') == Q9K_TRUE);
    CHECK(q9k_is_modname_char((uint8_t)'z') == Q9K_TRUE);
    CHECK(q9k_is_modname_char((uint8_t)'_') == Q9K_TRUE);
    CHECK(q9k_is_modname_char((uint8_t)'.') == Q9K_TRUE);
    CHECK(q9k_is_modname_char((uint8_t)'$') == Q9K_TRUE);
    CHECK(q9k_is_modname_char((uint8_t)'/') == Q9K_FALSE);
    CHECK(q9k_is_modname_char((uint8_t)'-') == Q9K_FALSE);
    CHECK(q9k_is_modname_char((uint8_t)' ') == Q9K_FALSE);
    CHECK(q9k_is_modname_char((uint8_t)0x00U) == Q9K_FALSE);
    CHECK(q9k_is_modname_char((uint8_t)0x80U) == Q9K_FALSE);

    /* NUL-terminated module names with max_len bound. */
    CHECK(q9k_modname_eq_nul(nul_init, sizeof(nul_init), "init") == Q9K_TRUE);
    CHECK(q9k_modname_eq_nul(nul_init, sizeof(nul_init), "INIT") == Q9K_TRUE);
    CHECK(q9k_modname_eq_nul(nul_init, sizeof(nul_init), "init2") == Q9K_FALSE);
    CHECK(q9k_modname_eq_nul(non_term, sizeof(non_term), "init") == Q9K_FALSE);
    CHECK(q9k_modname_eq_nul(nul_init, 0U, "") == Q9K_FALSE);
    CHECK(q9k_modname_eq_nul(NULL, 4U, "init") == Q9K_FALSE);
    CHECK(q9k_modname_eq_nul(nul_init, 5U, NULL) == Q9K_FALSE);

    /* Bit-7 or NUL-terminated module names with path-separator termination on target. */
    CHECK(q9k_modname_eq_highbit(hb_dd, sizeof(hb_dd), "dd") == Q9K_TRUE);
    CHECK(q9k_modname_eq_highbit(hb_dd, sizeof(hb_dd), "DD/startup") == Q9K_TRUE);
    CHECK(q9k_modname_eq_highbit(hb_dd, sizeof(hb_dd), "dd ") == Q9K_TRUE);
    CHECK(q9k_modname_eq_highbit(hb_dd, sizeof(hb_dd), "dd0") == Q9K_FALSE);
    CHECK(q9k_modname_eq_highbit(hb_sysgo, sizeof(hb_sysgo), "sysgo") == Q9K_TRUE);
    CHECK(q9k_modname_eq_highbit(hb_sysgo, 4U, "sysgo") == Q9K_FALSE);
    CHECK(q9k_modname_eq_highbit(nul_init, sizeof(nul_init), "init/extra") == Q9K_TRUE);
    CHECK(q9k_modname_eq_highbit(nul_init, sizeof(nul_init), "init_x") == Q9K_FALSE);
    CHECK(q9k_modname_eq_highbit(non_term, sizeof(non_term), "init") == Q9K_FALSE);
    CHECK(q9k_modname_eq_highbit(NULL, 2U, "dd") == Q9K_FALSE);
    CHECK(q9k_modname_eq_highbit(hb_dd, 2U, NULL) == Q9K_FALSE);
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
    test_memory();
    test_strings();
    test_case_and_modnames();
    printf("kernel_common string (%s): %u/%u checks passed\n",
           Q9K_MODE_HEADER_ONLY ? "header-only" : "external", g_checks - g_failures, g_checks);
    return g_failures == 0U ? 0 : 1;
}
