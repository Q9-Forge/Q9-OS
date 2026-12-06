/*-------------------------------------------------------------------------------------------------
 * File:         q9k_moddir.h
 *
 * Description:  Portable Q9-System module directory shared by kernel_x86 and kernel_arm64:
 *               memory scan for little-endian modules, hierarchical module directories,
 *               case-insensitive lookup by name/type, revision replacement, link counting and
 *               group memory release. Supports both external and header-only linkage (see
 *               q9k_base.h).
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

#ifndef Q9K_MODDIR_H
#define Q9K_MODDIR_H

#include "q9k_module.h"

/* Unused directory slot / no alternate search directory. */
#define Q9K_MODDIR_NONE    0xFFFFU

#define Q9K_MODDIR_DIRS    32U      /* module directories incl. the root */
#define Q9K_MODDIR_DIRNAME 32U      /* room for a directory name + NUL */
#define Q9K_MODDIR_LEAF    64U      /* room for a module name + NUL */

/* One module directory slot; module == NULL marks a free slot. */
typedef struct Q9K_ModDirEntry {
    const uint8_t *module;          /* address of the module in memory */
    Q9K_ModuleInfo info;            /* decoded header */
    uint16_t link_count;            /* number of active links */
    uint8_t *group;                 /* memory block of a loaded module file, NULL for boot */
    uint32_t group_size;            /* size of that block */
    uint16_t dir;                   /* module directory (0 = root) */
} Q9K_ModDirEntry;

/* One module sub-directory (number 0 is the root, always in use). */
typedef struct Q9K_ModSubDir {
    char name[Q9K_MODDIR_DIRNAME];
    uint16_t parent;                /* parent directory (root: itself) */
    uint16_t perm;                  /* access permissions */
    uint32_t owner;                 /* group.user of the creator */
    uint8_t used;
} Q9K_ModSubDir;

/* Result of a path walk (q9k_moddir_walk). */
typedef struct Q9K_ModDirPath {
    uint16_t dir;                   /* directory reached */
    uint8_t explicit_dir;           /* path named its directory ('/' or a.../) */
    char leaf[Q9K_MODDIR_LEAF];     /* element after directories, "" if none */
    const char *rest;               /* text after the leaf element */
} Q9K_ModDirPath;

struct Q9K_ModDir;

/* Return the memory block of a loaded module file once all its modules are gone. */
typedef void (*Q9K_ModDirRelease)(uint8_t *group, uint32_t size);

/* Change notification: entry == NULL when the module set changed, else link count changed. */
typedef void (*Q9K_ModDirHook)(struct Q9K_ModDir *dir, Q9K_ModDirEntry *entry);

/* Module directory over caller-provided slot storage. */
typedef struct Q9K_ModDir {
    Q9K_ModDirEntry *entries;
    uint32_t capacity;
    uint32_t count;
    Q9K_ModDirHook changed;         /* optional, NULL after init */
    Q9K_ModDirRelease release;      /* optional, NULL after init */
    uint16_t insert_dir;            /* directory new modules go into */
    uint16_t search[2];             /* search order: current, alternate (or NONE) */
    Q9K_ModSubDir dirs[Q9K_MODDIR_DIRS];
} Q9K_ModDir;

Q9K_API void q9k_moddir_init(Q9K_ModDir *dir, Q9K_ModDirEntry *storage, uint32_t capacity);
Q9K_API uint32_t q9k_moddir_insert(Q9K_ModDir *dir, const uint8_t *module,
                                   uint32_t available_size, Q9K_ModDirEntry **entry);
Q9K_API uint32_t q9k_moddir_scan(Q9K_ModDir *dir, const uint8_t *base, uint32_t size);
Q9K_API uint32_t q9k_moddir_find(const Q9K_ModDir *dir, const char *name,
                                 uint16_t type, Q9K_ModDirEntry **entry);
Q9K_API uint32_t q9k_moddir_find_in(const Q9K_ModDir *dir, const char *name,
                                    uint16_t type, uint16_t in_dir,
                                    Q9K_ModDirEntry **entry);
Q9K_API uint32_t q9k_moddir_count_in(const Q9K_ModDir *dir, uint16_t in_dir);
Q9K_API uint32_t q9k_moddir_link(Q9K_ModDir *dir, const char *name,
                                 uint16_t type, Q9K_ModDirEntry **entry);
Q9K_API uint32_t q9k_moddir_link_entry(Q9K_ModDir *dir, Q9K_ModDirEntry *entry);
Q9K_API Q9K_ModDirEntry *q9k_moddir_at(const Q9K_ModDir *dir, const uint8_t *module);
Q9K_API void q9k_moddir_set_group(Q9K_ModDir *dir, uint8_t *group, uint32_t size);
Q9K_API uint32_t q9k_moddir_unlink(Q9K_ModDir *dir, Q9K_ModDirEntry *entry);
Q9K_API const char *q9k_moddir_name(const Q9K_ModDirEntry *entry);
Q9K_API uint32_t q9k_moddir_walk(const Q9K_ModDir *dir, const char *path,
                                 Q9K_ModDirPath *result);
Q9K_API uint16_t q9k_moddir_child(const Q9K_ModDir *dir, uint16_t parent, const char *name);
Q9K_API uint32_t q9k_moddir_lookup_dir(const Q9K_ModDir *dir, const char *path,
                                       uint16_t *number);
Q9K_API uint32_t q9k_moddir_make_dir(Q9K_ModDir *dir, const char *path, uint16_t perm,
                                     uint32_t owner, uint16_t *number);
Q9K_API uint32_t q9k_moddir_delete_dir(Q9K_ModDir *dir, uint16_t number);

#ifdef Q9K_HEADER_ONLY
#include "q9k_moddir.c"
#endif

#endif /* Q9K_MODDIR_H */
