/*
 * File:        test_q9x86_moddir.c
 * Description: Host tests for the module directory (q9x86_moddir.c).
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 *   2    2026-11-14  fbl   Odd-address scan test; parity word is ~XOR.
 *   3    2026-11-15  fbl   Change hook, Q9X_ModDirLinkEntry, Q9X_ModDirAt;
 *                          loaded module groups.
 *   4    2026-11-17  fbl   Module sub-directories and paths.
 */

#include "q9x86_moddir.h"
#include "q9x86_errno.h"

#include <assert.h>
#include <string.h>

#define TEST_MODULE_SIZE 0x70U

/* Store a little-endian 16-bit value. */
static void put_u16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

/* Store a little-endian 32-bit value. */
static void put_u32(uint8_t *p, uint32_t value)
{
    put_u16(p, (uint16_t)value);
    put_u16(p + 2, (uint16_t)(value >> 16));
}

/*
 * make_module
 * Build a valid 0x70-byte module at p.
 *
 * Parameters:
 *   p        - destination (TEST_MODULE_SIZE bytes)
 *   name     - module name (at most 15 characters)
 *   type     - module type code
 *   revision - module revision
 * Returns:
 *   Nothing.
 */
static void make_module(uint8_t *p, const char *name, uint8_t type,
                        uint8_t revision)
{
    uint16_t checksum = 0;
    uint32_t i;

    memset(p, 0, TEST_MODULE_SIZE);
    put_u16(p + Q9X_MH_SYNC, Q9X_MODULE_SYNC);
    put_u32(p + Q9X_MH_SIZE, TEST_MODULE_SIZE);
    put_u32(p + Q9X_MH_NAME, 0x58U);
    put_u16(p + Q9X_MH_TYLAN, (uint16_t)((type << 8) | 0x01U));
    put_u16(p + Q9X_MH_ATTREV, (uint16_t)(0x8000U | revision));
    put_u32(p + Q9X_MH_EXEC, 0x68U);
    strcpy((char *)p + 0x58U, name);
    for (i = 0; i < Q9X_MODULE_HEADER_SIZE; i += 2U)
        checksum ^= (uint16_t)(p[i] | ((uint16_t)p[i + 1U] << 8));
    put_u16(p + Q9X_MH_PARITY, (uint16_t)~checksum);
}

static unsigned hook_calls;
static Q9X_ModDirEntry *hook_entry;

/* Change hook used by the test: remember the last notification. */
static void record_change(struct Q9X_ModDir *dir, Q9X_ModDirEntry *entry)
{
    (void)dir;
    ++hook_calls;
    hook_entry = entry;
}

static unsigned release_calls;
static uint8_t *released_group;
static uint32_t released_size;

/* Release hook used by the test: remember the released block. */
static void record_release(uint8_t *group, uint32_t size)
{
    ++release_calls;
    released_group = group;
    released_size = size;
}

int main(void)
{
    static uint8_t image[1024];
    Q9X_ModDirEntry storage[3];
    Q9X_ModDir dir;
    Q9X_ModDirEntry *entry = NULL;
    Q9X_ModDirEntry *other = NULL;

    /* Boot image: junk, three modules back to back, a corrupt one, junk. */
    memset(image, 0xA5, sizeof(image));
    put_u16(image + 6, Q9X_MODULE_SYNC);                /* stray sync word */
    make_module(image + 0x10, "kernel", Q9X_MT_SYSTEM, 0);
    make_module(image + 0x80, "Init", Q9X_MT_PROGRAM, 1);
    make_module(image + 0xF0, "init", Q9X_MT_PROGRAM, 2);   /* newer */
    make_module(image + 0x200, "broken", Q9X_MT_PROGRAM, 0);
    image[0x200 + Q9X_MH_PARITY] ^= 0x10U;

    Q9X_ModDirInit(&dir, storage, 3U);
    assert(Q9X_ModDirScan(&dir, image, sizeof(image)) == 3U);
    assert(dir.count == 2U);                 /* "init" replaced "Init" */

    /* Lookup: case-insensitive, type filter, highest revision. */
    assert(Q9X_ModDirFind(&dir, "KERNEL", Q9X_MT_ANY, &entry) == Q9_ERR_OK);
    assert(entry->module == image + 0x10 && entry->info.type == Q9X_MT_SYSTEM);
    assert(Q9X_ModDirFind(&dir, "kernel", Q9X_MT_PROGRAM, &entry) == Q9_ERR_MNF);
    assert(Q9X_ModDirFind(&dir, "init", Q9X_MT_PROGRAM, &entry) == Q9_ERR_OK);
    assert(entry->module == image + 0xF0 && entry->info.revision == 2U);
    assert(strcmp(Q9X_ModDirName(entry), "init") == 0);
    assert(Q9X_ModDirFind(&dir, "broken", Q9X_MT_ANY, &entry) == Q9_ERR_MNF);
    assert(Q9X_ModDirFind(&dir, "", Q9X_MT_ANY, &entry) == Q9_ERR_BNAM);

    /* Link counting. */
    assert(Q9X_ModDirLink(&dir, "init", Q9X_MT_ANY, &entry) == Q9_ERR_OK);
    assert(Q9X_ModDirLink(&dir, "init", Q9X_MT_ANY, &other) == Q9_ERR_OK);
    assert(entry == other && entry->link_count == 2U);
    assert(Q9X_ModDirUnlink(&dir, entry) == Q9_ERR_OK);

    /* A linked module is not replaced, an equal revision never is. */
    make_module(image + 0x300, "init", Q9X_MT_PROGRAM, 9);
    assert(Q9X_ModDirInsert(&dir, image + 0x300, TEST_MODULE_SIZE, NULL)
           == Q9_ERR_KWNMOD);
    assert(Q9X_ModDirUnlink(&dir, entry) == Q9_ERR_OK);
    assert(Q9X_ModDirUnlink(&dir, entry) == Q9_ERR_MNF);
    assert(Q9X_ModDirInsert(&dir, image + 0x300, TEST_MODULE_SIZE, &other)
           == Q9_ERR_OK);
    assert(other == entry && entry->info.revision == 9U);
    assert(Q9X_ModDirInsert(&dir, image + 0x10, TEST_MODULE_SIZE, NULL)
           == Q9_ERR_KWNMOD);

    /* Error mapping and the directory-full case. */
    assert(Q9X_ModDirInsert(&dir, image + 0x200, TEST_MODULE_SIZE, NULL)
           == Q9_ERR_BMHP);
    assert(Q9X_ModDirInsert(&dir, image, TEST_MODULE_SIZE, NULL) == Q9_ERR_BMID);
    make_module(image + 0x380, "third", Q9X_MT_PROGRAM, 0);
    assert(Q9X_ModDirInsert(&dir, image + 0x380, TEST_MODULE_SIZE, NULL)
           == Q9_ERR_OK);
    make_module(image + 0x200, "fourth", Q9X_MT_PROGRAM, 0);
    assert(Q9X_ModDirInsert(&dir, image + 0x200, TEST_MODULE_SIZE, NULL)
           == Q9_ERR_DIRFUL);
    assert(dir.count == 3U);

    /* Modules at odd addresses (after an odd-sized module) are found. */
    memset(image, 0, sizeof(image));
    make_module(image + 0x21, "odd1", Q9X_MT_PROGRAM, 0);
    make_module(image + 0x21 + TEST_MODULE_SIZE, "odd2", Q9X_MT_PROGRAM, 0);
    Q9X_ModDirInit(&dir, storage, 3U);
    assert(Q9X_ModDirScan(&dir, image, sizeof(image)) == 2U);
    assert(Q9X_ModDirFind(&dir, "odd2", Q9X_MT_ANY, &entry) == Q9_ERR_OK);
    assert(entry->module == image + 0x21 + TEST_MODULE_SIZE);

    /* Change hook: NULL after an insert, the entry after link changes;
     * lookup by address. */
    dir.changed = record_change;
    make_module(image + 0x200, "hooked", Q9X_MT_PROGRAM, 0);
    assert(Q9X_ModDirInsert(&dir, image + 0x200, TEST_MODULE_SIZE, &other)
           == Q9_ERR_OK);
    assert(hook_calls == 1U && hook_entry == NULL);
    assert(Q9X_ModDirAt(&dir, image + 0x200) == other);
    assert(Q9X_ModDirAt(&dir, image + 0x201) == NULL);
    assert(Q9X_ModDirLinkEntry(&dir, other) == Q9_ERR_OK);
    assert(hook_calls == 2U && hook_entry == other && other->link_count == 1U);
    assert(Q9X_ModDirUnlink(&dir, other) == Q9_ERR_OK);
    assert(hook_calls == 3U && other->link_count == 0U);

    /* Loaded file with two modules: each leaves the directory with its
     * last link, the block is released after the second one. */
    memset(image, 0, sizeof(image));
    make_module(image, "load1", Q9X_MT_PROGRAM, 0);
    make_module(image + TEST_MODULE_SIZE, "load2", Q9X_MT_PROGRAM, 0);
    Q9X_ModDirInit(&dir, storage, 3U);
    dir.release = record_release;
    assert(Q9X_ModDirInsert(&dir, image, 2U * TEST_MODULE_SIZE, &entry)
           == Q9_ERR_OK);
    assert(Q9X_ModDirInsert(&dir, image + TEST_MODULE_SIZE, TEST_MODULE_SIZE,
                            &other) == Q9_ERR_OK);
    Q9X_ModDirSetGroup(&dir, image, 2U * TEST_MODULE_SIZE);
    assert(entry->group == image && other->group == image);
    assert(Q9X_ModDirLinkEntry(&dir, entry) == Q9_ERR_OK);
    assert(Q9X_ModDirLinkEntry(&dir, other) == Q9_ERR_OK);
    assert(Q9X_ModDirUnlink(&dir, entry) == Q9_ERR_OK);
    assert(dir.count == 1U && release_calls == 0U);
    assert(Q9X_ModDirFind(&dir, "load1", Q9X_MT_ANY, NULL) == Q9_ERR_MNF);
    assert(Q9X_ModDirUnlink(&dir, other) == Q9_ERR_OK);
    assert(dir.count == 0U && release_calls == 1U);
    assert(released_group == image && released_size == 2U * TEST_MODULE_SIZE);

    /* Sub-directories: the same name once per directory, lookup in the
     * current then the alternate directory, explicit paths. */
    {
        uint16_t a = 0U;
        uint16_t b = 0U;
        uint16_t n = 0U;
        Q9X_ModDirPath walk;

        memset(image, 0, sizeof(image));
        make_module(image, "same", Q9X_MT_PROGRAM, 0);
        make_module(image + TEST_MODULE_SIZE, "same", Q9X_MT_PROGRAM, 0);
        make_module(image + 2U * TEST_MODULE_SIZE, "only", Q9X_MT_PROGRAM, 0);
        Q9X_ModDirInit(&dir, storage, 3U);
        assert(Q9X_ModDirMakeDir(&dir, "a", 0x777U, 0U, &a) == Q9_ERR_OK);
        assert(Q9X_ModDirMakeDir(&dir, "/a/b", 0x777U, 0U, &b) == Q9_ERR_OK);
        assert(Q9X_ModDirMakeDir(&dir, "A", 0x777U, 0U, NULL) == Q9_ERR_KWNMOD);
        assert(Q9X_ModDirMakeDir(&dir, "x/y", 0x777U, 0U, NULL) == Q9_ERR_MNF);
        assert(Q9X_ModDirMakeDir(&dir, "/", 0x777U, 0U, NULL) == Q9_ERR_BNAM);
        assert(Q9X_ModDirInsert(&dir, image, TEST_MODULE_SIZE, NULL)
               == Q9_ERR_OK);                            /* root */
        dir.insert_dir = a;
        assert(Q9X_ModDirInsert(&dir, image + TEST_MODULE_SIZE,
                                TEST_MODULE_SIZE, &other) == Q9_ERR_OK);
        assert(other->dir == a);
        assert(Q9X_ModDirInsert(&dir, image + 2U * TEST_MODULE_SIZE,
                                TEST_MODULE_SIZE, NULL) == Q9_ERR_OK);
        assert(Q9X_ModDirInsert(&dir, image + TEST_MODULE_SIZE,
                                TEST_MODULE_SIZE, NULL) == Q9_ERR_KWNMOD);
        assert(Q9X_ModDirCountIn(&dir, a) == 2U && Q9X_ModDirCountIn(&dir, 0U) == 1U);

        /* Current root: "same" is the root one, "only" is unknown. */
        assert(Q9X_ModDirFind(&dir, "same", Q9X_MT_ANY, &entry) == Q9_ERR_OK);
        assert(entry->module == image);
        assert(Q9X_ModDirFind(&dir, "only", Q9X_MT_ANY, &entry) == Q9_ERR_MNF);
        assert(Q9X_ModDirFind(&dir, "a/only", Q9X_MT_ANY, &entry) == Q9_ERR_OK);
        assert(Q9X_ModDirFind(&dir, "/a/same", Q9X_MT_ANY, &entry) == Q9_ERR_OK);
        assert(entry->module == image + TEST_MODULE_SIZE);
        assert(Q9X_ModDirFind(&dir, "/a/b/same", Q9X_MT_ANY, &entry)
               == Q9_ERR_MNF);
        /* No directory "same": the first element is the module name. */
        assert(Q9X_ModDirFind(&dir, "/same/x/y", Q9X_MT_ANY, &entry) == Q9_ERR_OK);
        assert(entry->module == image);

        /* Current a, alternate root. */
        dir.search[0] = a;
        dir.search[1] = 0U;
        assert(Q9X_ModDirFind(&dir, "same", Q9X_MT_ANY, &entry) == Q9_ERR_OK);
        assert(entry->module == image + TEST_MODULE_SIZE);
        assert(Q9X_ModDirFind(&dir, "only", Q9X_MT_ANY, NULL) == Q9_ERR_OK);
        assert(Q9X_ModDirFind(&dir, "/same", Q9X_MT_ANY, &entry) == Q9_ERR_OK);
        assert(entry->module == image);
        assert(Q9X_ModDirLookupDir(&dir, "b", &n) == Q9_ERR_OK && n == b);
        assert(Q9X_ModDirLookupDir(&dir, "/", &n) == Q9_ERR_OK && n == 0U);
        assert(Q9X_ModDirLookupDir(&dir, "only", &n) == Q9_ERR_MNF);
        assert(Q9X_ModDirWalk(&dir, "b/zz", &walk) == Q9_ERR_OK);
        assert(walk.dir == b && walk.explicit_dir && strcmp(walk.leaf, "zz") == 0);

        /* Delete: not while it holds a directory or modules. */
        assert(Q9X_ModDirDeleteDir(&dir, 0U) == Q9_ERR_PARAM);
        assert(Q9X_ModDirDeleteDir(&dir, a) == Q9_ERR_DNE);
        assert(Q9X_ModDirDeleteDir(&dir, b) == Q9_ERR_OK);
        assert(Q9X_ModDirDeleteDir(&dir, a) == Q9_ERR_DNE);   /* modules */
        assert(Q9X_ModDirLookupDir(&dir, "b", &n) == Q9_ERR_MNF);
    }
    return 0;
}
