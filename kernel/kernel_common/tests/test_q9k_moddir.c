/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_moddir.c
 *
 * Description:  Host test of kernel_common/q9k_moddir: insert, case-insensitive lookup by name
 *               and type, revision replacement and link-count protection, link/unlink and group
 *               release, memory scan, sub-directory creation/walk/delete, directory-full and
 *               NULL/invalid argument paths.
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
#include "q9k_modcheck.h"
#include "q9k_moddir.h"
#include "q9k_string.h"

static unsigned int g_checks;
static unsigned int g_failures;
static uint8_t *g_last_released;
static uint32_t g_last_released_size;
static unsigned int g_release_calls;
static unsigned int g_hook_calls;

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
 * Function:     on_release / on_change
 * Description:  Callbacks used to verify group release and directory change hooks.
 * Parameter:    callback parameters
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void on_release(uint8_t *group, uint32_t size)
{
    g_last_released = group;
    g_last_released_size = size;
    ++g_release_calls;
}

static void on_change(Q9K_ModDir *dir, Q9K_ModDirEntry *entry)
{
    (void)dir;
    (void)entry;
    ++g_hook_calls;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     make_module
 * Description:  Builds a valid minimal little-endian module with given name, type and revision.
 * Parameter:    uint8_t *buf                     target buffer (>= 0x70 bytes)
 *               uint32_t size                    module size
 *               const char *name                 module name
 *               uint16_t type                    module type
 *               uint16_t rev                     revision
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void make_module(uint8_t *buf, uint32_t size, const char *name,
                        uint16_t type, uint16_t rev)
{
    size_t nlen = q9k_strlen(name);

    q9k_memset(buf, 0, (size_t)size);
    q9k_write_u16_le(buf + Q9K_MH_SYNC, Q9K_MODULE_SYNC);
    q9k_write_u16_le(buf + Q9K_MH_SYSREV, 2U);
    q9k_write_u32_le(buf + Q9K_MH_SIZE, size);
    q9k_write_u32_le(buf + Q9K_MH_NAME, Q9K_MODULE_HEADER_SIZE);
    q9k_write_u16_le(buf + Q9K_MH_TYLAN, (uint16_t)((type << 8) | 0x01U));
    q9k_write_u16_le(buf + Q9K_MH_ATTREV, (uint16_t)(0x8000U | (rev & 0xFFU)));
    q9k_write_u32_le(buf + Q9K_MH_EXEC, Q9K_MODULE_HEADER_SIZE + 0x10U);
    q9k_memcpy(buf + Q9K_MODULE_HEADER_SIZE, name, nlen + 1U);
    (void)q9k_header_parity_set_le16(buf, Q9K_MODULE_HEADER_SIZE);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_insert_find_and_revisions
 * Description:  Tests insertion, case-insensitive lookup, type filtering, revision replacement,
 *               directory-full and invalid/NULL argument paths.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_insert_find_and_revisions(void)
{
    Q9K_ModDir dir;
    Q9K_ModDirEntry slots[2];
    Q9K_ModDirEntry *e = NULL;
    uint8_t m1[0x70];
    uint8_t m1_new[0x70];
    uint8_t m2[0x70];
    uint8_t m3[0x70];

    make_module(m1, sizeof(m1), "SysGo", Q9K_MT_PROGRAM, 1U);
    make_module(m1_new, sizeof(m1_new), "sysgo", Q9K_MT_PROGRAM, 2U);
    make_module(m2, sizeof(m2), "DriverA", Q9K_MT_DRIVER, 1U);
    make_module(m3, sizeof(m3), "Extra", Q9K_MT_PROGRAM, 1U);

    q9k_moddir_init(&dir, slots, 2U);
    dir.changed = on_change;
    g_hook_calls = 0U;

    /* Invalid / NULL arguments. */
    CHECK(q9k_moddir_insert(NULL, m1, sizeof(m1), NULL) == Q9K_ERR_PARAM);
    CHECK(q9k_moddir_find(&dir, NULL, Q9K_MT_ANY, &e) == Q9K_ERR_BNAM);
    CHECK(q9k_moddir_find(&dir, "", Q9K_MT_ANY, &e) == Q9K_ERR_BNAM);
    CHECK(q9k_moddir_find(&dir, "missing", Q9K_MT_ANY, &e) == Q9K_ERR_MNF);

    /* Bad parity rejected with Q9K_ERR_BMHP. */
    m1[Q9K_MH_EDIT] ^= 1U;
    CHECK(q9k_moddir_insert(&dir, m1, sizeof(m1), NULL) == Q9K_ERR_BMHP);
    m1[Q9K_MH_EDIT] ^= 1U;

    /* Insert and case-insensitive lookup. */
    CHECK(q9k_moddir_insert(&dir, m1, sizeof(m1), &e) == Q9K_ERR_OK);
    CHECK(e != NULL && dir.count == 1U && g_hook_calls == 1U);
    CHECK(q9k_moddir_find(&dir, "SYSGO", Q9K_MT_PROGRAM, &e) == Q9K_ERR_OK);
    CHECK(e->module == m1);
    CHECK(q9k_moddir_find(&dir, "sysgo", Q9K_MT_DRIVER, &e) == Q9K_ERR_MNF);
    CHECK(q9k_moddir_find(&dir, "sysgo", Q9K_MT_ANY, &e) == Q9K_ERR_OK);
    CHECK(q9k_moddir_at(&dir, m1) == e);
    CHECK(q9k_moddir_at(&dir, m2) == NULL);

    /* Same or older revision rejected with KWNMOD; newer idle revision replaces it. */
    CHECK(q9k_moddir_insert(&dir, m1, sizeof(m1), NULL) == Q9K_ERR_KWNMOD);
    CHECK(q9k_moddir_insert(&dir, m1_new, sizeof(m1_new), &e) == Q9K_ERR_OK);
    CHECK(e->module == m1_new && e->info.revision == 2U && dir.count == 1U);

    /* Fill directory and verify DIRFUL. */
    CHECK(q9k_moddir_insert(&dir, m2, sizeof(m2), NULL) == Q9K_ERR_OK);
    CHECK(dir.count == 2U);
    CHECK(q9k_moddir_insert(&dir, m3, sizeof(m3), NULL) == Q9K_ERR_DIRFUL);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_links_groups_and_scan
 * Description:  Tests link/unlink counts, group release on last unlink, and byte-wise scan.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_links_groups_and_scan(void)
{
    Q9K_ModDir dir;
    Q9K_ModDirEntry slots[4];
    Q9K_ModDirEntry *e = NULL;
    uint8_t bundle[0x100];
    uint8_t newer[0x70];

    q9k_memset(bundle, 0xAA, sizeof(bundle));
    make_module(bundle + 3U, 0x70U, "ModA", Q9K_MT_PROGRAM, 1U);
    make_module(bundle + 3U + 0x70U, 0x70U, "ModB", Q9K_MT_SUBROUTINE, 1U);
    make_module(newer, sizeof(newer), "ModA", Q9K_MT_PROGRAM, 5U);

    q9k_moddir_init(&dir, slots, 4U);
    dir.release = on_release;
    g_last_released = NULL;
    g_last_released_size = 0U;
    g_release_calls = 0U;

    /* Scan finds both unaligned modules. */
    CHECK(q9k_moddir_scan(&dir, bundle, sizeof(bundle)) == 2U);
    CHECK(dir.count == 2U);

    /* Attach loaded group to both modules. */
    q9k_moddir_set_group(&dir, bundle, sizeof(bundle));

    /* Link ModA: while linked, even a newer revision cannot replace it. */
    CHECK(q9k_moddir_link(&dir, "moda", Q9K_MT_ANY, &e) == Q9K_ERR_OK);
    CHECK(e->link_count == 1U);
    CHECK(q9k_moddir_insert(&dir, newer, sizeof(newer), NULL) == Q9K_ERR_KWNMOD);

    /* Second link and two unlinks: ModA leaves directory, group stays because ModB is present. */
    CHECK(q9k_moddir_link_entry(&dir, e) == Q9K_ERR_OK && e->link_count == 2U);
    CHECK(q9k_moddir_unlink(&dir, e) == Q9K_ERR_OK && e->link_count == 1U);
    CHECK(q9k_moddir_unlink(&dir, e) == Q9K_ERR_OK);
    CHECK(dir.count == 1U && g_release_calls == 0U);
    CHECK(q9k_moddir_unlink(&dir, e) == Q9K_ERR_MNF);

    /* Link and unlink ModB: last module of bundle drops -> group is released. */
    CHECK(q9k_moddir_link(&dir, "modb", Q9K_MT_SUBROUTINE, &e) == Q9K_ERR_OK);
    CHECK(q9k_moddir_unlink(&dir, e) == Q9K_ERR_OK);
    CHECK(dir.count == 0U && g_release_calls == 1U);
    CHECK(g_last_released == bundle && g_last_released_size == sizeof(bundle));
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_subdirs
 * Description:  Tests sub-directory creation, lookup, path walk, insertion and deletion rules.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_subdirs(void)
{
    Q9K_ModDir dir;
    Q9K_ModDirEntry slots[4];
    Q9K_ModDirEntry *e = NULL;
    uint8_t mod[0x70];
    uint16_t sub = 0U;
    uint16_t found_dir = 0U;

    make_module(mod, sizeof(mod), "Tool", Q9K_MT_PROGRAM, 1U);
    q9k_moddir_init(&dir, slots, 4U);

    CHECK(q9k_moddir_make_dir(&dir, "/cmds", 0x0777U, 0U, &sub) == Q9K_ERR_OK);
    CHECK(sub != 0U);
    CHECK(q9k_moddir_make_dir(&dir, "/CMDS", 0x0777U, 0U, NULL) == Q9K_ERR_KWNMOD);
    CHECK(q9k_moddir_lookup_dir(&dir, "/cmds", &found_dir) == Q9K_ERR_OK && found_dir == sub);
    CHECK(q9k_moddir_delete_dir(&dir, 0U) == Q9K_ERR_PARAM);

    /* Insert module into /cmds; non-empty directory cannot be deleted. */
    dir.insert_dir = sub;
    CHECK(q9k_moddir_insert(&dir, mod, sizeof(mod), &e) == Q9K_ERR_OK);
    CHECK(q9k_moddir_count_in(&dir, sub) == 1U);
    CHECK(q9k_moddir_find(&dir, "/cmds/tool", Q9K_MT_PROGRAM, &e) == Q9K_ERR_OK);
    CHECK(q9k_moddir_find_in(&dir, "tool", Q9K_MT_PROGRAM, 0U, &e) == Q9K_ERR_MNF);
    CHECK(q9k_moddir_delete_dir(&dir, sub) == Q9K_ERR_DNE);

    /* Make it owned by a group, link & unlink -> empty directory can now be deleted. */
    q9k_moddir_set_group(&dir, mod, sizeof(mod));
    CHECK(q9k_moddir_link_entry(&dir, e) == Q9K_ERR_OK);
    CHECK(q9k_moddir_unlink(&dir, e) == Q9K_ERR_OK);
    CHECK(q9k_moddir_delete_dir(&dir, sub) == Q9K_ERR_OK);
    CHECK(q9k_moddir_lookup_dir(&dir, "/cmds", &found_dir) == Q9K_ERR_MNF);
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
    test_insert_find_and_revisions();
    test_links_groups_and_scan();
    test_subdirs();
    printf("kernel_common moddir (%s): %u/%u checks passed\n",
           Q9K_MODE_HEADER_ONLY ? "header-only" : "external", g_checks - g_failures, g_checks);
    return g_failures == 0U ? 0 : 1;
}
