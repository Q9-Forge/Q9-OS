//-------------------------------------------------------------------------------------------------
// File:         q9x86_moddir.h
//
// Description:  Module directory: memory scan for Q9 modules, lookup by name/type and link
//               counting.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_MODDIR_H
#define Q9X86_MODDIR_H

#include "q9x86_module.h"

/* One module directory slot; module == NULL marks a free slot. */
typedef struct {
    const uint8_t *module;      /* address of the module in memory */
    Q9X_ModuleInfo info;        /* decoded header */
    uint16_t link_count;        /* number of active links */
    uint8_t *group;             /* memory block of a loaded module file,
                                   NULL for modules found in memory */
    uint32_t group_size;        /* size of that block */
    uint16_t dir;               /* module directory (0 = root) */
} Q9X_ModDirEntry;

/* No directory (unused second search directory). */
#define Q9X_MODDIR_NONE 0xFFFFU

#define Q9X_MODDIR_DIRS     32U     /* module directories incl. the root */
#define Q9X_MODDIR_DIRNAME  32U     /* room for a directory name + NUL */
#define Q9X_MODDIR_LEAF     64U     /* room for a module name + NUL */

/* One module directory (number 0 is the root, always in use). */
typedef struct {
    char name[Q9X_MODDIR_DIRNAME];
    uint16_t parent;            /* parent directory (root: itself) */
    uint16_t perm;              /* access permissions */
    uint32_t owner;             /* group.user of the creator */
    uint8_t used;
} Q9X_ModSubDir;

/* Result of a path walk (Q9X_ModDirWalk). */
typedef struct {
    uint16_t dir;               /* directory reached */
    uint8_t explicit_dir;       /* path named its directory ('/' or a.../) */
    char leaf[Q9X_MODDIR_LEAF]; /* element after the directories, "" none */
    const char *rest;           /* text after the leaf element */
} Q9X_ModDirPath;

struct Q9X_ModDir;

/* Return the memory block of a loaded module file (all its modules gone). */
typedef void (*Q9X_ModDirRelease)(uint8_t *group, uint32_t size);

/*
 * Change notification: entry == NULL after a module was entered (the set
 * of modules changed), otherwise after the link count of entry changed.
 */
typedef void (*Q9X_ModDirHook)(struct Q9X_ModDir *dir, Q9X_ModDirEntry *entry);

/* Module directory over caller-provided slot storage. */
typedef struct Q9X_ModDir {
    Q9X_ModDirEntry *entries;
    uint32_t capacity;
    uint32_t count;
    Q9X_ModDirHook changed;     /* optional, NULL after Q9X_ModDirInit */
    Q9X_ModDirRelease release;  /* optional, NULL after Q9X_ModDirInit */
    uint16_t insert_dir;        /* directory new modules go into */
    uint16_t search[2];         /* directories a plain name is searched
                                   in, in this order (current, alternate);
                                   Q9X_MODDIR_NONE = unused */
    Q9X_ModSubDir dirs[Q9X_MODDIR_DIRS];
} Q9X_ModDir;

/* Bind a directory to its slot storage and clear all slots. */
void Q9X_ModDirInit(Q9X_ModDir *dir, Q9X_ModDirEntry *storage, uint32_t capacity);

/* Validate one module and enter it into the directory. */
uint32_t Q9X_ModDirInsert(Q9X_ModDir *dir, const uint8_t *module,
                          uint32_t available_size, Q9X_ModDirEntry **entry);

/* Scan a memory range for modules; returns the number inserted. */
uint32_t Q9X_ModDirScan(Q9X_ModDir *dir, const uint8_t *base, uint32_t size);

/* Find a module by name (case-insensitive) and type (0 = any) in the
 * search directories (search[0], then search[1]). */
uint32_t Q9X_ModDirFind(const Q9X_ModDir *dir, const char *name,
                        uint16_t type, Q9X_ModDirEntry **entry);

/* Find a module by name and type in one given directory only. */
uint32_t Q9X_ModDirFindIn(const Q9X_ModDir *dir, const char *name,
                          uint16_t type, uint16_t in_dir,
                          Q9X_ModDirEntry **entry);

/* Number of modules in one directory. */
uint32_t Q9X_ModDirCountIn(const Q9X_ModDir *dir, uint16_t in_dir);

/* Find a module and increment its link count. */
uint32_t Q9X_ModDirLink(Q9X_ModDir *dir, const char *name,
                        uint16_t type, Q9X_ModDirEntry **entry);

/* Increment the link count of an entry already found (Q$Forkm). */
uint32_t Q9X_ModDirLinkEntry(Q9X_ModDir *dir, Q9X_ModDirEntry *entry);

/* Find the entry of the module at an exact address, NULL if none. */
Q9X_ModDirEntry *Q9X_ModDirAt(const Q9X_ModDir *dir, const uint8_t *module);

/* Mark the modules of [group, group + size) as loaded into that block. */
void Q9X_ModDirSetGroup(Q9X_ModDir *dir, uint8_t *group, uint32_t size);

/* Decrement the link count of a directory entry; a loaded module whose
 * count reaches zero leaves the directory (and its block when unused). */
uint32_t Q9X_ModDirUnlink(Q9X_ModDir *dir, Q9X_ModDirEntry *entry);

/* Return the module name stored in the module image. */
const char *Q9X_ModDirName(const Q9X_ModDirEntry *entry);

/* Walk the directory elements of a path ("/a/b/x", "a/x", "x"). */
uint32_t Q9X_ModDirWalk(const Q9X_ModDir *dir, const char *path,
                        Q9X_ModDirPath *result);

/* Sub-directory of parent with the given name, Q9X_MODDIR_NONE if none. */
uint16_t Q9X_ModDirChild(const Q9X_ModDir *dir, uint16_t parent,
                         const char *name);

/* Directory named by a path whose every element is a directory. */
uint32_t Q9X_ModDirLookupDir(const Q9X_ModDir *dir, const char *path,
                             uint16_t *number);

/* Create a directory; the last path element is its name. */
uint32_t Q9X_ModDirMakeDir(Q9X_ModDir *dir, const char *path, uint16_t perm,
                           uint32_t owner, uint16_t *number);

/* Delete an empty directory (no modules, no sub-directories). */
uint32_t Q9X_ModDirDeleteDir(Q9X_ModDir *dir, uint16_t number);

#endif /* Q9X86_MODDIR_H */
