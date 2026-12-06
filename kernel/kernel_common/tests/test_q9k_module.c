/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_module.c
 *
 * Description:  Host test of kernel_common/q9k_module and q9k_initmod: header validation,
 *               sync/size/name/offset/parity error paths, module name extraction, initialized-data
 *               copy and code/data relocation lists, and init module configuration decoding.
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

#include "q9k_endian.h"
#include "q9k_errno.h"
#include "q9k_initmod.h"
#include "q9k_modcheck.h"
#include "q9k_module.h"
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
 * Function:     build_base_module
 * Description:  Builds a minimal valid little-endian module header and NUL-terminated name.
 * Parameter:    uint8_t *buf                     target buffer
 *               uint32_t size                    total module size (>= 0x68)
 *               const char *name                 module name
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void build_base_module(uint8_t *buf, uint32_t size, const char *name)
{
    uint32_t name_off = Q9K_MODULE_HEADER_SIZE;
    size_t nlen = q9k_strlen(name);

    q9k_memset(buf, 0, (size_t)size);
    q9k_write_u16_le(buf + Q9K_MH_SYNC, Q9K_MODULE_SYNC);
    q9k_write_u16_le(buf + Q9K_MH_SYSREV, 2U);
    q9k_write_u32_le(buf + Q9K_MH_SIZE, size);
    q9k_write_u32_le(buf + Q9K_MH_NAME, name_off);
    q9k_write_u16_le(buf + Q9K_MH_TYLAN, (uint16_t)((Q9K_MT_PROGRAM << 8) | 0x01U));
    q9k_write_u16_le(buf + Q9K_MH_ATTREV, 0x8003U);
    q9k_write_u16_le(buf + Q9K_MH_EDIT, 7U);
    q9k_write_u32_le(buf + Q9K_MH_EXEC, Q9K_MODULE_HEADER_SIZE + 0x10U);
    q9k_memcpy(buf + name_off, name, nlen + 1U);
    (void)q9k_header_parity_set_le16(buf, Q9K_MODULE_HEADER_SIZE);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_validate_and_name
 * Description:  Tests header validation, decoded fields, entry calculation and error paths.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_validate_and_name(void)
{
    uint8_t mod[0x80];
    Q9K_ModuleInfo info;
    char name[16];

    build_base_module(mod, sizeof(mod), "hello");

    CHECK(q9k_module_validate(NULL, sizeof(mod), &info) == Q9K_MODULE_BAD_ARGUMENT);
    CHECK(q9k_module_validate(mod, sizeof(mod), NULL) == Q9K_MODULE_BAD_ARGUMENT);
    CHECK(q9k_module_validate(mod, Q9K_MODULE_HEADER_SIZE - 1U, &info) == Q9K_MODULE_TOO_SMALL);
    CHECK(q9k_module_validate(mod, sizeof(mod), &info) == Q9K_MODULE_OK);
    CHECK(info.size == sizeof(mod));
    CHECK(info.type == Q9K_MT_PROGRAM && info.language == 1U);
    CHECK(info.attributes == 0x80U && info.revision == 3U && info.edition == 7U);
    CHECK(q9k_module_entry(mod, 0x10000U) == 0x10000U + Q9K_MODULE_HEADER_SIZE + 0x10U);
    CHECK(q9k_module_entry(NULL, 0x10000U) == 0U);
    CHECK(q9k_module_requires_relocation(&info) == Q9K_FALSE);
    CHECK(q9k_module_requires_relocation(NULL) == Q9K_FALSE);

    /* Name copy and truncation handling. */
    CHECK(q9k_module_name(mod, sizeof(mod), name, sizeof(name)) == Q9K_MODULE_OK);
    CHECK(q9k_strcmp(name, "hello") == 0);
    CHECK(q9k_module_name(mod, sizeof(mod), name, 4U) == Q9K_MODULE_BAD_NAME);
    CHECK(q9k_strcmp(name, "hel") == 0);
    CHECK(q9k_module_name(mod, sizeof(mod), NULL, 4U) == Q9K_MODULE_BAD_ARGUMENT);
    CHECK(q9k_module_name(mod, sizeof(mod), name, 0U) == Q9K_MODULE_BAD_ARGUMENT);

    /* Bad parity. */
    mod[Q9K_MH_EDIT] ^= 1U;
    CHECK(q9k_module_validate(mod, sizeof(mod), &info) == Q9K_MODULE_BAD_PARITY);
    mod[Q9K_MH_EDIT] ^= 1U;

    /* Bad sync. */
    mod[0] ^= 0xFFU;
    CHECK(q9k_module_validate(mod, sizeof(mod), &info) == Q9K_MODULE_BAD_SYNC);
    mod[0] ^= 0xFFU;

    /* Bad size (declared larger than available). */
    CHECK(q9k_module_validate(mod, sizeof(mod) - 1U, &info) == Q9K_MODULE_BAD_SIZE);

    /* Bad stack + data wrap. */
    q9k_write_u32_le(mod + Q9K_MH_DATA, 0x80000000U);
    q9k_write_u32_le(mod + Q9K_MH_STACK, 0x80000000U);
    (void)q9k_header_parity_set_le16(mod, Q9K_MODULE_HEADER_SIZE);
    CHECK(q9k_module_validate(mod, sizeof(mod), &info) == Q9K_MODULE_BAD_OFFSET);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_relocation
 * Description:  Tests initialized-data layout and code/data pointer relocation lists.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_relocation(void)
{
    uint8_t mod[0xC0];
    uint8_t data[0x20];
    Q9K_ModuleInfo info;
    uint32_t idata_off = 0x70U;
    uint32_t idref_off = 0x80U;

    build_base_module(mod, sizeof(mod), "reloc");
    q9k_write_u32_le(mod + Q9K_MH_DATA, sizeof(data));
    q9k_write_u32_le(mod + Q9K_MH_IDATA, idata_off);
    q9k_write_u32_le(mod + Q9K_MH_IDREF, idref_off);
    (void)q9k_header_parity_set_le16(mod, Q9K_MODULE_HEADER_SIZE);

    /* idata: 4 zero bytes, 8 initialized bytes (two u32 words at offsets 4 and 8). */
    q9k_write_u32_le(mod + idata_off + 0U, 4U);
    q9k_write_u32_le(mod + idata_off + 4U, 8U);
    q9k_write_u32_le(mod + idata_off + 8U, 0x00000010U);  /* code pointer at data+4 */
    q9k_write_u32_le(mod + idata_off + 12U, 0x00000008U); /* data pointer at data+8 */

    /* idref: code list {high=0, count=1, off=4}, terminator {0,0};
     *        data list {high=0, count=1, off=8}, terminator {0,0}. */
    q9k_write_u16_le(mod + idref_off + 0U, 0U);
    q9k_write_u16_le(mod + idref_off + 2U, 1U);
    q9k_write_u16_le(mod + idref_off + 4U, 4U);
    q9k_write_u16_le(mod + idref_off + 6U, 0U);
    q9k_write_u16_le(mod + idref_off + 8U, 0U);
    q9k_write_u16_le(mod + idref_off + 10U, 0U);
    q9k_write_u16_le(mod + idref_off + 12U, 1U);
    q9k_write_u16_le(mod + idref_off + 14U, 8U);
    q9k_write_u16_le(mod + idref_off + 16U, 0U);
    q9k_write_u16_le(mod + idref_off + 18U, 0U);

    CHECK(q9k_module_validate(mod, sizeof(mod), &info) == Q9K_MODULE_OK);
    CHECK(q9k_module_requires_relocation(&info) == Q9K_TRUE);

    q9k_memset(data, 0xCC, sizeof(data));
    CHECK(q9k_module_init_data(mod, sizeof(mod), data, sizeof(data),
                               0x200000U, 0x300000U) == Q9K_MODULE_OK);
    CHECK(q9k_read_u32_le(data + 0U) == 0U);
    CHECK(q9k_read_u32_le(data + 4U) == 0x200010U);
    CHECK(q9k_read_u32_le(data + 8U) == 0x300008U);
    CHECK(q9k_read_u32_le(data + 12U) == 0U);
    CHECK(q9k_read_u32_le(data + 28U) == 0U);

    /* Data buffer too small rejected. */
    CHECK(q9k_module_init_data(mod, sizeof(mod), data, sizeof(data) - 4U,
                               0x200000U, 0x300000U) == Q9K_MODULE_BAD_RELOCATION);
    CHECK(q9k_module_init_data(NULL, sizeof(mod), data, sizeof(data), 0U, 0U)
          == Q9K_MODULE_BAD_ARGUMENT);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_initmod
 * Description:  Tests decoding of a valid init configuration module and error paths.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_initmod(void)
{
    uint8_t mod[0x120];
    Q9K_ModuleInfo info;
    Q9K_InitConfig cfg;
    uint32_t rec = Q9K_MODULE_HEADER_SIZE + 0x10U;
    uint32_t str_sysgo = rec + 0x68U;
    uint32_t str_term = str_sysgo + 8U;

    build_base_module(mod, sizeof(mod), Q9K_INIT_MODULE_NAME);
    q9k_write_u32_le(mod + Q9K_MH_EXEC, rec);
    (void)q9k_header_parity_set_le16(mod, Q9K_MODULE_HEADER_SIZE);

    q9k_memcpy(mod + str_sysgo, "sysgo", 6U);
    q9k_memcpy(mod + str_term, "/term", 6U);
    q9k_write_u32_le(mod + rec + 0x14U, str_sysgo); /* sysgo */
    q9k_write_u32_le(mod + rec + 0x20U, str_term);  /* console */
    q9k_write_u16_le(mod + rec + 0x3CU, 64U);       /* procs */
    q9k_write_u16_le(mod + rec + 0x3EU, 128U);      /* paths */
    q9k_write_u16_le(mod + rec + 0x42U, 100U);      /* ticks_per_second */
    mod[rec + 0x56U] = 0x05U;                       /* compat */
    q9k_write_u16_le(mod + rec + 0x58U, 16U);       /* max_signals */

    CHECK(q9k_module_validate(mod, sizeof(mod), &info) == Q9K_MODULE_OK);
    CHECK(q9k_initmod_parse(NULL, &info, &cfg) == Q9K_ERR_PARAM);
    CHECK(q9k_initmod_parse(mod, NULL, &cfg) == Q9K_ERR_PARAM);
    CHECK(q9k_initmod_parse(mod, &info, NULL) == Q9K_ERR_PARAM);
    CHECK(q9k_initmod_parse(mod, &info, &cfg) == Q9K_ERR_OK);
    CHECK(q9k_strcmp(cfg.sysgo, "sysgo") == 0);
    CHECK(q9k_strcmp(cfg.console, "/term") == 0);
    CHECK(q9k_strcmp(cfg.install_name, "") == 0);
    CHECK(cfg.procs == 64U && cfg.paths == 128U && cfg.ticks_per_second == 100U);
    CHECK(cfg.compat == 0x05U && cfg.max_signals == 16U);

    /* Out-of-bounds string offset rejected. */
    q9k_write_u32_le(mod + rec + 0x14U, sizeof(mod) + 4U);
    CHECK(q9k_initmod_parse(mod, &info, &cfg) == Q9K_ERR_BMID);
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
    test_validate_and_name();
    test_relocation();
    test_initmod();
    printf("kernel_common module (%s): %u/%u checks passed\n",
           Q9K_MODE_HEADER_ONLY ? "header-only" : "external", g_checks - g_failures, g_checks);
    return g_failures == 0U ? 0 : 1;
}
