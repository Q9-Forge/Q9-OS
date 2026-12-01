//-------------------------------------------------------------------------------------------------
// File:         q9x86_moddir.c
//
// Description:  Module directory. Modules are found by scanning memory for the sync word and
//               validating each hit, the boot-time method before a file system exists.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Named constants instead of numbers                                       | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_moddir.h"
#include "q9x86_errno.h"

#include <stddef.h>

//-------------------------------------------------------------------------------------------------
// Function:     fold_case
// Description:  Fold an ASCII letter to lower case (module names ignore case).
// Parameter:    char c                           character
// Return:       char                             lower-case character
//-------------------------------------------------------------------------------------------------
static char fold_case(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

//-------------------------------------------------------------------------------------------------
// Function:     name_equal
// Description:  Compare two NUL-terminated names case-insensitively; 1 when equal.
// Parameter:    const char *left                 first name
//               const char *right                second name
// Return:       int                              1 when equal, else 0
//-------------------------------------------------------------------------------------------------
static int name_equal(const char *left, const char *right)
{
    while (*left != '\0' && fold_case(*left) == fold_case(*right)) {
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

//-------------------------------------------------------------------------------------------------
// Function:     name_char
// Description:  Character allowed in a Q9 name (letters, digits, '_', '.', '$').
// Parameter:    char c                           character
// Return:       int                              non-zero when allowed
//-------------------------------------------------------------------------------------------------
static int name_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '$';
}

//-------------------------------------------------------------------------------------------------
// Function:     find_in
// Description:  Search one module directory for a name/type match; among several matches the
//               highest revision wins.
// Parameter:    const Q9X_ModDir *dir            module directory
//               const char *name                 module name
//               uint16_t type                    module type, Q9X_MT_ANY matches every type
//               uint16_t in_dir                  directory number
// Return:       Q9X_ModDirEntry *                The best matching entry or NULL.
//-------------------------------------------------------------------------------------------------
static Q9X_ModDirEntry *find_in(const Q9X_ModDir *dir, const char *name,
                                uint16_t type, uint16_t in_dir)
{
    Q9X_ModDirEntry *best = NULL;
    uint32_t i;

    for (i = 0U; i < dir->capacity; ++i) {
        Q9X_ModDirEntry *entry = &dir->entries[i];

        if (entry->module == NULL || entry->dir != in_dir)
            continue;
        if (type != Q9X_MT_ANY && entry->info.type != type)
            continue;
        if (!name_equal(Q9X_ModDirName(entry), name))
            continue;
        if (best == NULL || entry->info.revision > best->info.revision)
            best = entry;
    }
    return best;
}

//-------------------------------------------------------------------------------------------------
// Function:     find_entry
// Description:  Search the current, then the alternate module directory.
// Parameter:    const Q9X_ModDir *dir            module directory
//               const char *name                 name
//               uint16_t type                    module type, 0 = any
// Return:       Q9X_ModDirEntry *                entry or NULL
//-------------------------------------------------------------------------------------------------
static Q9X_ModDirEntry *find_entry(const Q9X_ModDir *dir, const char *name,
                                   uint16_t type)
{
    Q9X_ModDirEntry *found = find_in(dir, name, type, dir->search[0]);

    if (found == NULL && dir->search[1] != Q9X_MODDIR_NONE &&
        dir->search[1] != dir->search[0])
        found = find_in(dir, name, type, dir->search[1]);
    return found;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirInit
// Description:  Bind a directory to its slot storage and mark all slots free.
// Parameter:    Q9X_ModDir *dir                  module directory
//               Q9X_ModDirEntry *storage         array of capacity entries
//               uint32_t capacity                number of slots
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_ModDirInit(Q9X_ModDir *dir, Q9X_ModDirEntry *storage, uint32_t capacity)
{
    uint32_t i;

    dir->entries = storage;
    dir->capacity = capacity;
    dir->count = 0U;
    dir->changed = NULL;
    dir->release = NULL;
    dir->insert_dir = 0U;
    dir->search[0] = 0U;
    dir->search[1] = Q9X_MODDIR_NONE;
    for (i = 0U; i < capacity; ++i) {
        storage[i].module = NULL;
        storage[i].link_count = 0U;
        storage[i].group = NULL;
        storage[i].group_size = 0U;
        storage[i].dir = 0U;
    }
    for (i = 0U; i < Q9X_MODDIR_DIRS; ++i) {
        dir->dirs[i].name[0] = '\0';
        dir->dirs[i].parent = 0U;
        dir->dirs[i].perm = 0U;
        dir->dirs[i].owner = 0U;
        dir->dirs[i].used = 0U;
    }
    dir->dirs[0].perm = 0x0777U;        /* the root: open for everybody */
    dir->dirs[0].used = 1U;
}

//-------------------------------------------------------------------------------------------------
// Function:     group_in_use
// Description:  Non-zero while a used entry still lies in the memory block group.
// Parameter:    const Q9X_ModDir *dir            module directory
//               const uint8_t *group             memory block
// Return:       int                              non-zero while in use
//-------------------------------------------------------------------------------------------------
static int group_in_use(const Q9X_ModDir *dir, const uint8_t *group)
{
    uint32_t i;

    for (i = 0U; i < dir->capacity; ++i) {
        if (dir->entries[i].module != NULL && dir->entries[i].group == group)
            return 1;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     drop_group
// Description:  Hand a loaded block back once no module of it is left in the directory.
// Parameter:    Q9X_ModDir *dir                  module directory
//               uint8_t *group                   memory block
//               uint32_t size                    size in bytes
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void drop_group(Q9X_ModDir *dir, uint8_t *group, uint32_t size)
{
    if (group != NULL && !group_in_use(dir, group) && dir->release != NULL)
        dir->release(group, size);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirName
// Description:  Return the name of a directory entry.
// Parameter:    const Q9X_ModDirEntry *entry     used directory entry
// Return:       const char *                     Pointer to the NUL-terminated name inside the
//                                                module image.
//-------------------------------------------------------------------------------------------------
const char *Q9X_ModDirName(const Q9X_ModDirEntry *entry)
{
    return (const char *)(entry->module + entry->info.name_offset);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirInsert
// Description:  Validate a module and enter it. A module with the same name and type replaces an
//               unlinked older revision; otherwise the first one stays.
// Parameter:    Q9X_ModDir *dir                  module directory
//               const uint8_t *module            candidate module
//               uint32_t available_size          readable bytes at module
//               Q9X_ModDirEntry **entry          optional: receives the directory entry
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BMID, Q9_ERR_BMHP,
//                                                Q9_ERR_KWNMOD or Q9_ERR_DIRFUL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ModDirInsert(Q9X_ModDir *dir, const uint8_t *module,
                          uint32_t available_size, Q9X_ModDirEntry **entry)
{
    Q9X_ModuleInfo info;
    Q9X_ModDirEntry *slot;
    enum Q9X_ModuleError error;
    uint8_t *old_group = NULL;
    uint32_t old_size = 0U;
    uint32_t i;

    error = Q9X_ValidateModule(module, available_size, &info);
    if (error == Q9X_MODULE_BAD_PARITY)
        return Q9_ERR_BMHP;
    if (error != Q9X_MODULE_OK)
        return Q9_ERR_BMID;

    slot = find_in(dir, (const char *)(module + info.name_offset), info.type,
                   dir->insert_dir);
    if (slot != NULL) {
        /* Known module: only a newer revision may replace an idle one. */
        if (info.revision <= slot->info.revision || slot->link_count != 0U)
            return Q9_ERR_KWNMOD;
        old_group = slot->group;
        old_size = slot->group_size;
    } else {
        for (i = 0U; i < dir->capacity && dir->entries[i].module != NULL; ++i) {
            /* look for a free slot */
        }
        if (i == dir->capacity)
            return Q9_ERR_DIRFUL;
        slot = &dir->entries[i];
        ++dir->count;
    }

    slot->module = module;
    slot->info = info;
    slot->link_count = 0U;
    slot->group = NULL;
    slot->group_size = 0U;
    slot->dir = dir->insert_dir;
    drop_group(dir, old_group, old_size);   /* replaced loaded module */
    if (entry != NULL)
        *entry = slot;
    if (dir->changed != NULL)
        dir->changed(dir, NULL);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirScan
// Description:  Scan a memory range byte by byte for the sync word, validate each hit and skip
//               over every accepted module. Byte steps are required because modules may have an
//               odd size and then follow each other unaligned.
// Parameter:    Q9X_ModDir *dir                  module directory
//               const uint8_t *base              start of the range
//               uint32_t size                    size of the range in bytes
// Return:       uint32_t                         Number of modules entered into the directory.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ModDirScan(Q9X_ModDir *dir, const uint8_t *base, uint32_t size)
{
    uint32_t offset = 0U;
    uint32_t inserted = 0U;

    while (offset <= size && size - offset >= Q9X_MODULE_HEADER_SIZE) {
        Q9X_ModuleInfo info;

        /* Match the selected architecture sync in little-endian byte order. */
        if (base[offset] == (Q9X_MODULE_SYNC & 0xffU) &&
            base[offset + 1U] == (Q9X_MODULE_SYNC >> 8) &&
            Q9X_ValidateModule(base + offset, size - offset, &info)
                == Q9X_MODULE_OK) {
            if (Q9X_ModDirInsert(dir, base + offset, size - offset, NULL)
                    == Q9_ERR_OK)
                ++inserted;
            offset += info.size;                   /* skip the module */
            continue;
        }
        ++offset;
    }
    return inserted;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirFind
// Description:  Look up a module without changing its link count.
// Parameter:    const Q9X_ModDir *dir            module directory
//               const char *name                 module name (case-insensitive)
//               uint16_t type                    module type or Q9X_MT_ANY
//               Q9X_ModDirEntry **entry          receives the entry
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BNAM (empty name) or
//                                                Q9_ERR_MNF.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ModDirFind(const Q9X_ModDir *dir, const char *name,
                        uint16_t type, Q9X_ModDirEntry **entry)
{
    Q9X_ModDirEntry *found;
    Q9X_ModDirPath path;
    uint32_t error;

    const char *p;

    if (name == NULL || name[0] == '\0')
        return Q9_ERR_BNAM;
    for (p = name; *p != '\0' && *p != '/'; ++p) {
        /* look for a path separator */
    }
    if (*p == '\0') {
        /* Plain name, taken as it is (header names may hold any byte). */
        found = find_entry(dir, name, type);
        if (found == NULL)
            return Q9_ERR_MNF;
        if (entry != NULL)
            *entry = found;
        return Q9_ERR_OK;
    }
    error = Q9X_ModDirWalk(dir, name, &path);
    if (error != Q9_ERR_OK)
        return error;
    if (path.leaf[0] == '\0')
        return Q9_ERR_BNAM;
    /* "/x" and "a/x" name their directory; a plain name is searched in
     * the current, then the alternate directory. */
    found = path.explicit_dir ? find_in(dir, path.leaf, type, path.dir)
                              : find_entry(dir, path.leaf, type);
    if (found == NULL)
        return Q9_ERR_MNF;
    if (entry != NULL)
        *entry = found;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirFindIn
// Description:  Look up a module in one given directory only.
// Parameter:    const Q9X_ModDir *dir            module directory
//               const char *name                 module name (case-insensitive)
//               uint16_t type                    module type or Q9X_MT_ANY
//               uint16_t in_dir                  directory number
//               Q9X_ModDirEntry **entry          receives the entry
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BNAM (empty name) or
//                                                Q9_ERR_MNF.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ModDirFindIn(const Q9X_ModDir *dir, const char *name,
                          uint16_t type, uint16_t in_dir,
                          Q9X_ModDirEntry **entry)
{
    Q9X_ModDirEntry *found;

    if (name == NULL || name[0] == '\0')
        return Q9_ERR_BNAM;
    found = find_in(dir, name, type, in_dir);
    if (found == NULL)
        return Q9_ERR_MNF;
    if (entry != NULL)
        *entry = found;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirCountIn
// Description:  Count the modules of one directory.
// Parameter:    const Q9X_ModDir *dir            module directory
//               uint16_t in_dir                  directory number
// Return:       uint32_t                         Number of used entries in that directory.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ModDirCountIn(const Q9X_ModDir *dir, uint16_t in_dir)
{
    uint32_t i;
    uint32_t count = 0U;

    for (i = 0U; i < dir->capacity; ++i) {
        if (dir->entries[i].module != NULL && dir->entries[i].dir == in_dir)
            ++count;
    }
    return count;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirLink
// Description:  Look up a module and count one more user (Q$Link).
// Parameter:    Q9X_ModDir *dir                  module directory
//               const char *name                 module name (case-insensitive)
//               uint16_t type                    module type or Q9X_MT_ANY
//               Q9X_ModDirEntry **entry          receives the entry
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BNAM, Q9_ERR_MNF or
//                                                Q9_ERR_MODBSY (count saturated).
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ModDirLink(Q9X_ModDir *dir, const char *name,
                        uint16_t type, Q9X_ModDirEntry **entry)
{
    Q9X_ModDirEntry *found = NULL;
    uint32_t error = Q9X_ModDirFind(dir, name, type, &found);

    if (error != Q9_ERR_OK)
        return error;
    error = Q9X_ModDirLinkEntry(dir, found);
    if (error == Q9_ERR_OK && entry != NULL)
        *entry = found;
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirLinkEntry
// Description:  Count one more user of an entry the caller already holds.
// Parameter:    Q9X_ModDir *dir                  module directory
//               Q9X_ModDirEntry *entry           used directory entry
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_MODBSY (count saturated).
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ModDirLinkEntry(Q9X_ModDir *dir, Q9X_ModDirEntry *entry)
{
    if (entry->link_count == UINT16_MAX)      /* saturated */
        return Q9_ERR_MODBSY;
    ++entry->link_count;
    if (dir->changed != NULL)
        dir->changed(dir, entry);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirAt
// Description:  Find the entry of the module that starts at the given address.
// Parameter:    const Q9X_ModDir *dir            module directory
//               const uint8_t *module            module header address
// Return:       Q9X_ModDirEntry *                The entry or NULL.
//-------------------------------------------------------------------------------------------------
Q9X_ModDirEntry *Q9X_ModDirAt(const Q9X_ModDir *dir, const uint8_t *module)
{
    uint32_t i;

    for (i = 0U; module != NULL && i < dir->capacity; ++i) {
        if (dir->entries[i].module == module)
            return &dir->entries[i];
    }
    return NULL;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirUnlink
// Description:  Drop one link (Q$UnLink). Boot modules stay in the directory even at link count
//               zero because their memory is not owned by the arena.
// Parameter:    Q9X_ModDir *dir                  module directory
//               Q9X_ModDirEntry *entry           entry returned by Q9X_ModDirLink
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_MNF (bad entry or not
//                                                linked).
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ModDirUnlink(Q9X_ModDir *dir, Q9X_ModDirEntry *entry)
{
    if (entry == NULL || entry < dir->entries ||
        entry >= dir->entries + dir->capacity ||
        entry->module == NULL || entry->link_count == 0U)
        return Q9_ERR_MNF;
    --entry->link_count;
    if (entry->link_count == 0U && entry->group != NULL) {
        /* A loaded module leaves the directory with its last link. */
        entry->module = NULL;
        --dir->count;
        drop_group(dir, entry->group, entry->group_size);
        entry->group = NULL;
        entry->group_size = 0U;
        if (dir->changed != NULL)
            dir->changed(dir, NULL);
        return Q9_ERR_OK;
    }
    if (dir->changed != NULL)
        dir->changed(dir, entry);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirWalk
// Description:  Follow the directory elements of a path. A leading '/' starts at the root,
//               otherwise at the current directory (search[0]). An element followed by '/' that
//               names a sub-directory is entered; the first other element is the leaf and the walk
//               stops there ("/r0/CMDS/x" with no directory r0 gives the leaf "r0", as I/O
//               managers expect).
// Parameter:    const Q9X_ModDir *dir            module directory
//               const char *path                 path name
//               Q9X_ModDirPath *result           receives directory, leaf and rest
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_BNAM (element too long, NULL
//                                                path).
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ModDirWalk(const Q9X_ModDir *dir, const char *path,
                        Q9X_ModDirPath *result)
{
    uint16_t at = dir->search[0];

    if (path == NULL)
        return Q9_ERR_BNAM;
    result->explicit_dir = 0U;
    if (*path == '/') {
        at = 0U;
        result->explicit_dir = 1U;
        ++path;
    }
    for (;;) {
        uint32_t n = 0U;
        uint16_t child;

        while (name_char(path[n])) {
            if (n + 1U >= sizeof(result->leaf))
                return Q9_ERR_BNAM;
            result->leaf[n] = path[n];
            ++n;
        }
        result->leaf[n] = '\0';
        if (n != 0U && path[n] == '/') {
            child = Q9X_ModDirChild(dir, at, result->leaf);
            if (child != Q9X_MODDIR_NONE) {
                at = child;
                result->explicit_dir = 1U;
                path += n + 1U;
                continue;
            }
        }
        result->dir = at;
        result->rest = path + n;
        return Q9_ERR_OK;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirChild
// Description:  Find a sub-directory by name (case-insensitive).
// Parameter:    const Q9X_ModDir *dir            module directory
//               uint16_t parent                  directory to look in
//               const char *name                 NUL-terminated name
// Return:       uint16_t                         Directory number or Q9X_MODDIR_NONE.
//-------------------------------------------------------------------------------------------------
uint16_t Q9X_ModDirChild(const Q9X_ModDir *dir, uint16_t parent,
                         const char *name)
{
    uint16_t i;

    for (i = 1U; i < Q9X_MODDIR_DIRS; ++i) {
        if (dir->dirs[i].used && dir->dirs[i].parent == parent &&
            name_equal(dir->dirs[i].name, name))
            return i;
    }
    return Q9X_MODDIR_NONE;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirLookupDir
// Description:  Find the directory a path names ("/", "a/b", "/a"; "" = current).
// Parameter:    const Q9X_ModDir *dir            module directory
//               const char *path                 path name
//               uint16_t *number                 receives the directory number
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BNAM or Q9_ERR_MNF (no such
//                                                directory).
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ModDirLookupDir(const Q9X_ModDir *dir, const char *path,
                             uint16_t *number)
{
    Q9X_ModDirPath walk;
    uint32_t error = Q9X_ModDirWalk(dir, path, &walk);
    uint16_t child;

    if (error != Q9_ERR_OK)
        return error;
    if (walk.leaf[0] == '\0') {
        *number = walk.dir;
        return Q9_ERR_OK;
    }
    child = Q9X_ModDirChild(dir, walk.dir, walk.leaf);
    if (child == Q9X_MODDIR_NONE || *walk.rest == '/')
        return Q9_ERR_MNF;
    *number = child;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirMakeDir
// Description:  Create a directory. All elements but the last must be directories.
// Parameter:    Q9X_ModDir *dir                  module directory
//               const char *path                 path name, the last element is the new name
//               uint16_t perm                    access permissions
//               uint32_t owner                   group.user of the creator
//               uint16_t *number                 optional: receives the directory number
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BNAM, Q9_ERR_MNF (parent
//                                                missing), Q9_ERR_KWNMOD (exists) or
//                                                Q9_ERR_DIRFUL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ModDirMakeDir(Q9X_ModDir *dir, const char *path, uint16_t perm,
                           uint32_t owner, uint16_t *number)
{
    Q9X_ModDirPath walk;
    uint32_t error = Q9X_ModDirWalk(dir, path, &walk);
    uint32_t n;
    uint16_t i;

    if (error != Q9_ERR_OK)
        return error;
    if (walk.leaf[0] == '\0')
        return Q9_ERR_BNAM;
    if (*walk.rest == '/')
        return Q9_ERR_MNF;
    for (n = 0U; walk.leaf[n] != '\0'; ++n) {
        /* measure */
    }
    if (n >= Q9X_MODDIR_DIRNAME)
        return Q9_ERR_BNAM;
    if (Q9X_ModDirChild(dir, walk.dir, walk.leaf) != Q9X_MODDIR_NONE)
        return Q9_ERR_KWNMOD;
    for (i = 1U; i < Q9X_MODDIR_DIRS && dir->dirs[i].used; ++i) {
        /* look for a free directory */
    }
    if (i == Q9X_MODDIR_DIRS)
        return Q9_ERR_DIRFUL;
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
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirDeleteDir
// Description:  Delete a directory without modules and sub-directories.
// Parameter:    Q9X_ModDir *dir                  module directory
//               uint16_t number                  directory number (not the root)
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_PARAM (root or unused) or
//                                                Q9_ERR_DNE (not empty).
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_ModDirDeleteDir(Q9X_ModDir *dir, uint16_t number)
{
    uint16_t i;

    if (number == 0U || number >= Q9X_MODDIR_DIRS || !dir->dirs[number].used)
        return Q9_ERR_PARAM;
    for (i = 1U; i < Q9X_MODDIR_DIRS; ++i) {
        if (dir->dirs[i].used && dir->dirs[i].parent == number)
            return Q9_ERR_DNE;
    }
    if (Q9X_ModDirCountIn(dir, number) != 0U)
        return Q9_ERR_DNE;
    dir->dirs[number].used = 0U;
    dir->dirs[number].name[0] = '\0';
    if (dir->changed != NULL)
        dir->changed(dir, NULL);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModDirSetGroup
// Description:  Record that the modules inside a memory block were loaded into it, so that the
//               block is returned when the last of them is unlinked.
// Parameter:    Q9X_ModDir *dir                  module directory
//               uint8_t *group                   memory block holding the module file
//               uint32_t size                    size of the block
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_ModDirSetGroup(Q9X_ModDir *dir, uint8_t *group, uint32_t size)
{
    uint32_t i;

    for (i = 0U; i < dir->capacity; ++i) {
        Q9X_ModDirEntry *entry = &dir->entries[i];

        if (entry->module >= group && entry->module < group + size) {
            entry->group = group;
            entry->group_size = size;
        }
    }
}
