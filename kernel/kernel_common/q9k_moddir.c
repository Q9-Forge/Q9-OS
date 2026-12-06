/*-------------------------------------------------------------------------------------------------
 * File:         q9k_moddir.c
 *
 * Description:  Portable Q9-System module directory implementation (see q9k_moddir.h). Uses
 *               q9k_module, q9k_string and q9k_errno with no host library dependencies.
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

#include "q9k_moddir.h"
#include "q9k_errno.h"
#include "q9k_string.h"

#ifndef Q9K_MODDIR_C
#define Q9K_MODDIR_C

#define Q9K_MODDIR_LINK_MAX  0xFFFFU
#define Q9K_MODDIR_ROOT_PERM 0x0777U

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_find_in_raw
 * Description:  Searches one module directory for a name/type match; highest revision wins.
 * Parameter:    const Q9K_ModDir *dir            module directory
 *               const char *name                 module name (case-insensitive)
 *               uint16_t type                    module type or Q9K_MT_ANY
 *               uint16_t in_dir                  directory number
 * Return:       Q9K_ModDirEntry *                best matching entry or NULL
 *-------------------------------------------------------------------------------------------------
 */
Q9K_PRIVATE Q9K_ModDirEntry *q9k_moddir_find_in_raw(const Q9K_ModDir *dir,
                                                    const char *name,
                                                    uint16_t type,
                                                    uint16_t in_dir)
{
    Q9K_ModDirEntry *best = NULL;
    uint32_t i;

    for (i = 0U; i < dir->capacity; ++i) {
        Q9K_ModDirEntry *entry = &dir->entries[i];

        if (entry->module == NULL || entry->dir != in_dir)
            continue;
        if (type != Q9K_MT_ANY && entry->info.type != type)
            continue;
        if (q9k_strcasecmp_ascii(q9k_moddir_name(entry), name) != 0)
            continue;
        if (best == NULL || entry->info.revision > best->info.revision)
            best = entry;
    }
    return best;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_find_entry
 * Description:  Searches the current, then the alternate module directory.
 * Parameter:    const Q9K_ModDir *dir            module directory
 *               const char *name                 module name
 *               uint16_t type                    module type or Q9K_MT_ANY
 * Return:       Q9K_ModDirEntry *                matching entry or NULL
 *-------------------------------------------------------------------------------------------------
 */
Q9K_PRIVATE Q9K_ModDirEntry *q9k_moddir_find_entry(const Q9K_ModDir *dir,
                                                   const char *name,
                                                   uint16_t type)
{
    Q9K_ModDirEntry *found = q9k_moddir_find_in_raw(dir, name, type, dir->search[0]);

    if (found == NULL && dir->search[1] != Q9K_MODDIR_NONE &&
        dir->search[1] != dir->search[0])
        found = q9k_moddir_find_in_raw(dir, name, type, dir->search[1]);
    return found;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_group_in_use
 * Description:  Returns Q9K_TRUE while any active entry still references group.
 * Parameter:    const Q9K_ModDir *dir            module directory
 *               const uint8_t *group             memory block
 * Return:       int                              Q9K_TRUE if still in use, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------
 */
Q9K_PRIVATE int q9k_moddir_group_in_use(const Q9K_ModDir *dir, const uint8_t *group)
{
    uint32_t i;

    for (i = 0U; i < dir->capacity; ++i) {
        if (dir->entries[i].module != NULL && dir->entries[i].group == group)
            return Q9K_TRUE;
    }
    return Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_drop_group
 * Description:  Hands a loaded block back once no module of it remains in the directory.
 * Parameter:    Q9K_ModDir *dir                  module directory
 *               uint8_t *group                   memory block
 *               uint32_t size                    size in bytes
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
Q9K_PRIVATE void q9k_moddir_drop_group(Q9K_ModDir *dir, uint8_t *group, uint32_t size)
{
    if (group != NULL && !q9k_moddir_group_in_use(dir, group) && dir->release != NULL)
        dir->release(group, size);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_init
 * Description:  Binds a directory to its slot storage and clears all slots and sub-directories.
 * Parameter:    Q9K_ModDir *dir                  module directory
 *               Q9K_ModDirEntry *storage         array of capacity entries
 *               uint32_t capacity                number of slots
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API void q9k_moddir_init(Q9K_ModDir *dir, Q9K_ModDirEntry *storage, uint32_t capacity)
{
    uint32_t i;

    if (dir == NULL)
        return;
    dir->entries = storage;
    dir->capacity = (storage != NULL) ? capacity : 0U;
    dir->count = 0U;
    dir->changed = NULL;
    dir->release = NULL;
    dir->insert_dir = 0U;
    dir->search[0] = 0U;
    dir->search[1] = Q9K_MODDIR_NONE;
    for (i = 0U; i < dir->capacity; ++i) {
        storage[i].module = NULL;
        storage[i].link_count = 0U;
        storage[i].group = NULL;
        storage[i].group_size = 0U;
        storage[i].dir = 0U;
    }
    for (i = 0U; i < Q9K_MODDIR_DIRS; ++i) {
        dir->dirs[i].name[0] = '\0';
        dir->dirs[i].parent = 0U;
        dir->dirs[i].perm = 0U;
        dir->dirs[i].owner = 0U;
        dir->dirs[i].used = 0U;
    }
    dir->dirs[0].perm = Q9K_MODDIR_ROOT_PERM;
    dir->dirs[0].used = 1U;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_name
 * Description:  Returns the NUL-terminated name pointer inside the module image.
 * Parameter:    const Q9K_ModDirEntry *entry     used directory entry
 * Return:       const char *                     module name, or "" if NULL
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API const char *q9k_moddir_name(const Q9K_ModDirEntry *entry)
{
    if (entry == NULL || entry->module == NULL)
        return "";
    return (const char *)(entry->module + entry->info.name_offset);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_insert
 * Description:  Validates a module and enters it. A newer revision replaces an unlinked older
 *               one of the same name and type in insert_dir; otherwise the existing one stays.
 * Parameter:    Q9K_ModDir *dir                  module directory
 *               const uint8_t *module            candidate module
 *               uint32_t available_size          readable bytes at module
 *               Q9K_ModDirEntry **entry          optional: receives the directory entry
 * Return:       uint32_t                         Q9K_ERR_OK, BMID, BMHP, KWNMOD or DIRFUL
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_moddir_insert(Q9K_ModDir *dir, const uint8_t *module,
                                   uint32_t available_size, Q9K_ModDirEntry **entry)
{
    Q9K_ModuleInfo info;
    Q9K_ModDirEntry *slot;
    enum Q9K_ModuleError error;
    uint8_t *old_group = NULL;
    uint32_t old_size = 0U;
    uint32_t i;

    if (dir == NULL)
        return Q9K_ERR_PARAM;
    error = q9k_module_validate(module, available_size, &info);
    if (error == Q9K_MODULE_BAD_PARITY)
        return Q9K_ERR_BMHP;
    if (error != Q9K_MODULE_OK)
        return Q9K_ERR_BMID;

    slot = q9k_moddir_find_in_raw(dir, (const char *)(module + info.name_offset),
                                  info.type, dir->insert_dir);
    if (slot != NULL) {
        if (info.revision <= slot->info.revision || slot->link_count != 0U)
            return Q9K_ERR_KWNMOD;
        old_group = slot->group;
        old_size = slot->group_size;
    } else {
        for (i = 0U; i < dir->capacity && dir->entries[i].module != NULL; ++i) {
            /* find a free slot */
        }
        if (i == dir->capacity)
            return Q9K_ERR_DIRFUL;
        slot = &dir->entries[i];
        ++dir->count;
    }

    slot->module = module;
    slot->info = info;
    slot->link_count = 0U;
    slot->group = NULL;
    slot->group_size = 0U;
    slot->dir = dir->insert_dir;
    q9k_moddir_drop_group(dir, old_group, old_size);
    if (entry != NULL)
        *entry = slot;
    if (dir->changed != NULL)
        dir->changed(dir, NULL);
    return Q9K_ERR_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_scan
 * Description:  Scans a memory range byte by byte for the sync word, validates each hit and
 *               skips over every accepted module.
 * Parameter:    Q9K_ModDir *dir                  module directory
 *               const uint8_t *base              start of range
 *               uint32_t size                    size of range in bytes
 * Return:       uint32_t                         number of modules entered
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_moddir_scan(Q9K_ModDir *dir, const uint8_t *base, uint32_t size)
{
    uint32_t offset = 0U;
    uint32_t inserted = 0U;

    if (dir == NULL || base == NULL)
        return 0U;
    while (offset <= size && size - offset >= Q9K_MODULE_HEADER_SIZE) {
        Q9K_ModuleInfo info;

        if (base[offset] == (uint8_t)(Q9K_MODULE_SYNC & 0xFFU) &&
            base[offset + 1U] == (uint8_t)(Q9K_MODULE_SYNC >> 8) &&
            q9k_module_validate(base + offset, size - offset, &info) == Q9K_MODULE_OK) {
            if (q9k_moddir_insert(dir, base + offset, size - offset, NULL) == Q9K_ERR_OK)
                ++inserted;
            offset += info.size;
            continue;
        }
        ++offset;
    }
    return inserted;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_find
 * Description:  Looks up a module without changing its link count.
 * Parameter:    const Q9K_ModDir *dir            module directory
 *               const char *name                 module name or path (case-insensitive)
 *               uint16_t type                    module type or Q9K_MT_ANY
 *               Q9K_ModDirEntry **entry          optional: receives the entry
 * Return:       uint32_t                         Q9K_ERR_OK, Q9K_ERR_BNAM or Q9K_ERR_MNF
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_moddir_find(const Q9K_ModDir *dir, const char *name,
                                 uint16_t type, Q9K_ModDirEntry **entry)
{
    Q9K_ModDirEntry *found;
    Q9K_ModDirPath path;
    uint32_t error;
    const char *p;

    if (dir == NULL || name == NULL || name[0] == '\0')
        return Q9K_ERR_BNAM;
    for (p = name; *p != '\0' && *p != '/'; ++p) {
        /* look for a path separator */
    }
    if (*p == '\0') {
        found = q9k_moddir_find_entry(dir, name, type);
        if (found == NULL)
            return Q9K_ERR_MNF;
        if (entry != NULL)
            *entry = found;
        return Q9K_ERR_OK;
    }
    error = q9k_moddir_walk(dir, name, &path);
    if (error != Q9K_ERR_OK)
        return error;
    if (path.leaf[0] == '\0')
        return Q9K_ERR_BNAM;
    found = path.explicit_dir ? q9k_moddir_find_in_raw(dir, path.leaf, type, path.dir)
                              : q9k_moddir_find_entry(dir, path.leaf, type);
    if (found == NULL)
        return Q9K_ERR_MNF;
    if (entry != NULL)
        *entry = found;
    return Q9K_ERR_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_find_in
 * Description:  Looks up a module in one given directory only.
 * Parameter:    const Q9K_ModDir *dir            module directory
 *               const char *name                 module name (case-insensitive)
 *               uint16_t type                    module type or Q9K_MT_ANY
 *               uint16_t in_dir                  directory number
 *               Q9K_ModDirEntry **entry          optional: receives the entry
 * Return:       uint32_t                         Q9K_ERR_OK, Q9K_ERR_BNAM or Q9K_ERR_MNF
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_moddir_find_in(const Q9K_ModDir *dir, const char *name,
                                    uint16_t type, uint16_t in_dir,
                                    Q9K_ModDirEntry **entry)
{
    Q9K_ModDirEntry *found;

    if (dir == NULL || name == NULL || name[0] == '\0')
        return Q9K_ERR_BNAM;
    found = q9k_moddir_find_in_raw(dir, name, type, in_dir);
    if (found == NULL)
        return Q9K_ERR_MNF;
    if (entry != NULL)
        *entry = found;
    return Q9K_ERR_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_count_in
 * Description:  Counts the active modules in one directory.
 * Parameter:    const Q9K_ModDir *dir            module directory
 *               uint16_t in_dir                  directory number
 * Return:       uint32_t                         number of active entries
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_moddir_count_in(const Q9K_ModDir *dir, uint16_t in_dir)
{
    uint32_t i;
    uint32_t count = 0U;

    if (dir == NULL)
        return 0U;
    for (i = 0U; i < dir->capacity; ++i) {
        if (dir->entries[i].module != NULL && dir->entries[i].dir == in_dir)
            ++count;
    }
    return count;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_link
 * Description:  Looks up a module and increments its link count (Q$Link).
 * Parameter:    Q9K_ModDir *dir                  module directory
 *               const char *name                 module name (case-insensitive)
 *               uint16_t type                    module type or Q9K_MT_ANY
 *               Q9K_ModDirEntry **entry          optional: receives the entry
 * Return:       uint32_t                         Q9K_ERR_OK, BNAM, MNF or MODBSY
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_moddir_link(Q9K_ModDir *dir, const char *name,
                                 uint16_t type, Q9K_ModDirEntry **entry)
{
    Q9K_ModDirEntry *found = NULL;
    uint32_t error = q9k_moddir_find(dir, name, type, &found);

    if (error != Q9K_ERR_OK)
        return error;
    error = q9k_moddir_link_entry(dir, found);
    if (error == Q9K_ERR_OK && entry != NULL)
        *entry = found;
    return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_link_entry
 * Description:  Increments the link count of an entry already held by the caller.
 * Parameter:    Q9K_ModDir *dir                  module directory
 *               Q9K_ModDirEntry *entry           used directory entry
 * Return:       uint32_t                         Q9K_ERR_OK, PARAM or MODBSY (saturated)
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_moddir_link_entry(Q9K_ModDir *dir, Q9K_ModDirEntry *entry)
{
    if (dir == NULL || entry == NULL)
        return Q9K_ERR_PARAM;
    if (entry->link_count == Q9K_MODDIR_LINK_MAX)
        return Q9K_ERR_MODBSY;
    ++entry->link_count;
    if (dir->changed != NULL)
        dir->changed(dir, entry);
    return Q9K_ERR_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_at
 * Description:  Finds the entry of the module starting at the exact given address.
 * Parameter:    const Q9K_ModDir *dir            module directory
 *               const uint8_t *module            module header address
 * Return:       Q9K_ModDirEntry *                entry or NULL
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API Q9K_ModDirEntry *q9k_moddir_at(const Q9K_ModDir *dir, const uint8_t *module)
{
    uint32_t i;

    if (dir == NULL || module == NULL)
        return NULL;
    for (i = 0U; i < dir->capacity; ++i) {
        if (dir->entries[i].module == module)
            return &dir->entries[i];
    }
    return NULL;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_unlink
 * Description:  Drops one link (Q$UnLink). Loaded modules (group != NULL) leave the directory
 *               and release their group block when the last link drops.
 * Parameter:    Q9K_ModDir *dir                  module directory
 *               Q9K_ModDirEntry *entry           entry returned by link/find
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_MNF
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_moddir_unlink(Q9K_ModDir *dir, Q9K_ModDirEntry *entry)
{
    uintptr_t e_addr;
    uintptr_t base_addr;
    uintptr_t end_addr;

    if (dir == NULL || entry == NULL || dir->entries == NULL || dir->capacity == 0U)
        return Q9K_ERR_MNF;
    e_addr = (uintptr_t)entry;
    base_addr = (uintptr_t)dir->entries;
    end_addr = (uintptr_t)(dir->entries + dir->capacity);
    if (e_addr < base_addr || e_addr >= end_addr ||
        entry->module == NULL || entry->link_count == 0U)
        return Q9K_ERR_MNF;
    --entry->link_count;
    if (entry->link_count == 0U && entry->group != NULL) {
        entry->module = NULL;
        --dir->count;
        q9k_moddir_drop_group(dir, entry->group, entry->group_size);
        entry->group = NULL;
        entry->group_size = 0U;
        if (dir->changed != NULL)
            dir->changed(dir, NULL);
        return Q9K_ERR_OK;
    }
    if (dir->changed != NULL)
        dir->changed(dir, entry);
    return Q9K_ERR_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_walk
 * Description:  Walks the directory elements of a path ("/a/b/x", "a/x", "x").
 * Parameter:    const Q9K_ModDir *dir            module directory
 *               const char *path                 path string
 *               Q9K_ModDirPath *result           receives directory, leaf and rest
 * Return:       uint32_t                         Q9K_ERR_OK or Q9K_ERR_BNAM
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_moddir_walk(const Q9K_ModDir *dir, const char *path,
                                 Q9K_ModDirPath *result)
{
    uint16_t at;

    if (dir == NULL || path == NULL || result == NULL)
        return Q9K_ERR_BNAM;
    at = dir->search[0];
    result->explicit_dir = 0U;
    if (*path == '/') {
        at = 0U;
        result->explicit_dir = 1U;
        ++path;
    }
    for (;;) {
        uint32_t n = 0U;
        uint16_t child;

        while (q9k_is_modname_char((uint8_t)path[n])) {
            if (n + 1U >= sizeof(result->leaf))
                return Q9K_ERR_BNAM;
            result->leaf[n] = path[n];
            ++n;
        }
        result->leaf[n] = '\0';
        if (n != 0U && path[n] == '/') {
            child = q9k_moddir_child(dir, at, result->leaf);
            if (child != Q9K_MODDIR_NONE) {
                at = child;
                result->explicit_dir = 1U;
                path += n + 1U;
                continue;
            }
        }
        result->dir = at;
        result->rest = path + n;
        return Q9K_ERR_OK;
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_child
 * Description:  Finds a sub-directory of parent by name (case-insensitive).
 * Parameter:    const Q9K_ModDir *dir            module directory
 *               uint16_t parent                  parent directory number
 *               const char *name                 NUL-terminated name
 * Return:       uint16_t                         directory number or Q9K_MODDIR_NONE
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint16_t q9k_moddir_child(const Q9K_ModDir *dir, uint16_t parent, const char *name)
{
    uint16_t i;

    if (dir == NULL || name == NULL)
        return Q9K_MODDIR_NONE;
    for (i = 1U; i < Q9K_MODDIR_DIRS; ++i) {
        if (dir->dirs[i].used && dir->dirs[i].parent == parent &&
            q9k_strcasecmp_ascii(dir->dirs[i].name, name) == 0)
            return i;
    }
    return Q9K_MODDIR_NONE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_lookup_dir
 * Description:  Resolves a path whose every element names a directory.
 * Parameter:    const Q9K_ModDir *dir            module directory
 *               const char *path                 directory path
 *               uint16_t *number                 receives the directory number
 * Return:       uint32_t                         Q9K_ERR_OK, Q9K_ERR_BNAM or Q9K_ERR_MNF
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_moddir_lookup_dir(const Q9K_ModDir *dir, const char *path,
                                       uint16_t *number)
{
    Q9K_ModDirPath walk;
    uint32_t error;
    uint16_t child;

    if (number == NULL)
        return Q9K_ERR_PARAM;
    error = q9k_moddir_walk(dir, path, &walk);
    if (error != Q9K_ERR_OK)
        return error;
    if (walk.leaf[0] == '\0') {
        *number = walk.dir;
        return Q9K_ERR_OK;
    }
    child = q9k_moddir_child(dir, walk.dir, walk.leaf);
    if (child == Q9K_MODDIR_NONE || *walk.rest == '/')
        return Q9K_ERR_MNF;
    *number = child;
    return Q9K_ERR_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_make_dir
 * Description:  Creates a new sub-directory; all leading path elements must already exist.
 * Parameter:    Q9K_ModDir *dir                  module directory
 *               const char *path                 path with new directory name as leaf
 *               uint16_t perm                    access permissions
 *               uint32_t owner                   creator group.user
 *               uint16_t *number                 optional: receives the directory number
 * Return:       uint32_t                         Q9K_ERR_OK, BNAM, MNF, KWNMOD or DIRFUL
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_moddir_make_dir(Q9K_ModDir *dir, const char *path, uint16_t perm,
                                     uint32_t owner, uint16_t *number)
{
    Q9K_ModDirPath walk;
    uint32_t error = q9k_moddir_walk(dir, path, &walk);
    uint32_t n;
    uint16_t i;

    if (error != Q9K_ERR_OK)
        return error;
    if (walk.leaf[0] == '\0')
        return Q9K_ERR_BNAM;
    if (*walk.rest == '/')
        return Q9K_ERR_MNF;
    for (n = 0U; walk.leaf[n] != '\0'; ++n) {
        /* measure */
    }
    if (n >= Q9K_MODDIR_DIRNAME)
        return Q9K_ERR_BNAM;
    if (q9k_moddir_child(dir, walk.dir, walk.leaf) != Q9K_MODDIR_NONE)
        return Q9K_ERR_KWNMOD;
    for (i = 1U; i < Q9K_MODDIR_DIRS && dir->dirs[i].used; ++i) {
        /* find a free directory slot */
    }
    if (i == Q9K_MODDIR_DIRS)
        return Q9K_ERR_DIRFUL;
    for (n = 0U; walk.leaf[n] != '\0'; ++n)
        dir->dirs[i].name[n] = walk.leaf[n];
    dir->dirs[i].name[n] = '\0';
    dir->dirs[i].parent = walk.dir;
    dir->dirs[i].perm = perm;
    dir->dirs[i].owner = owner;
    dir->dirs[i].used = 1U;
    if (number != NULL)
        *number = i;
    if (dir->changed != NULL)
        dir->changed(dir, NULL);
    return Q9K_ERR_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_delete_dir
 * Description:  Deletes an empty sub-directory (no modules and no child sub-directories).
 * Parameter:    Q9K_ModDir *dir                  module directory
 *               uint16_t number                  directory number (not root)
 * Return:       uint32_t                         Q9K_ERR_OK, Q9K_ERR_PARAM or Q9K_ERR_DNE
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_moddir_delete_dir(Q9K_ModDir *dir, uint16_t number)
{
    uint16_t i;

    if (dir == NULL || number == 0U || number >= Q9K_MODDIR_DIRS || !dir->dirs[number].used)
        return Q9K_ERR_PARAM;
    for (i = 1U; i < Q9K_MODDIR_DIRS; ++i) {
        if (dir->dirs[i].used && dir->dirs[i].parent == number)
            return Q9K_ERR_DNE;
    }
    if (q9k_moddir_count_in(dir, number) != 0U)
        return Q9K_ERR_DNE;
    dir->dirs[number].used = 0U;
    dir->dirs[number].name[0] = '\0';
    if (dir->changed != NULL)
        dir->changed(dir, NULL);
    return Q9K_ERR_OK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_moddir_set_group
 * Description:  Marks every module inside [group, group + size) as owned by that memory block.
 * Parameter:    Q9K_ModDir *dir                  module directory
 *               uint8_t *group                   memory block holding the module file
 *               uint32_t size                    size of the block in bytes
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API void q9k_moddir_set_group(Q9K_ModDir *dir, uint8_t *group, uint32_t size)
{
    uintptr_t g_start;
    uintptr_t g_end;
    uint32_t i;

    if (dir == NULL || group == NULL || size == 0U)
        return;
    g_start = (uintptr_t)group;
    g_end = g_start + (uintptr_t)size;
    if (g_end < g_start)
        return;
    for (i = 0U; i < dir->capacity; ++i) {
        Q9K_ModDirEntry *entry = &dir->entries[i];

        if (entry->module != NULL) {
            uintptr_t m_addr = (uintptr_t)entry->module;

            if (m_addr >= g_start && m_addr < g_end) {
                entry->group = group;
                entry->group_size = size;
            }
        }
    }
}

#endif /* Q9K_MODDIR_C */
