//-------------------------------------------------------------------------------------------------
// File:         q9x86_moddir.h
//
// Description:  Module directory: memory scan for Q9 modules, lookup by name/type and link
//               counting (compatibility facade forwarding to kernel_common/q9k_moddir.h).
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
// 26-12-06| 0.11| Forward Q9X_ModDir* types and API to kernel_common/q9k_moddir.h          | gud
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_MODDIR_H
#define Q9X86_MODDIR_H

#include "q9x86_module.h"
#include "../kernel_common/q9k_moddir.h"

#define Q9X_MODDIR_NONE      Q9K_MODDIR_NONE
#define Q9X_MODDIR_DIRS      Q9K_MODDIR_DIRS
#define Q9X_MODDIR_DIRNAME   Q9K_MODDIR_DIRNAME
#define Q9X_MODDIR_LEAF      Q9K_MODDIR_LEAF

typedef Q9K_ModDirEntry      Q9X_ModDirEntry;
typedef Q9K_ModSubDir        Q9X_ModSubDir;
typedef Q9K_ModDirPath       Q9X_ModDirPath;
typedef Q9K_ModDirRelease    Q9X_ModDirRelease;
typedef Q9K_ModDirHook       Q9X_ModDirHook;
#define Q9X_ModDir           Q9K_ModDir

#define Q9X_ModDirInit       q9k_moddir_init
#define Q9X_ModDirInsert     q9k_moddir_insert
#define Q9X_ModDirScan       q9k_moddir_scan
#define Q9X_ModDirFind       q9k_moddir_find
#define Q9X_ModDirFindIn     q9k_moddir_find_in
#define Q9X_ModDirCountIn    q9k_moddir_count_in
#define Q9X_ModDirLink       q9k_moddir_link
#define Q9X_ModDirLinkEntry  q9k_moddir_link_entry
#define Q9X_ModDirAt         q9k_moddir_at
#define Q9X_ModDirSetGroup   q9k_moddir_set_group
#define Q9X_ModDirUnlink     q9k_moddir_unlink
#define Q9X_ModDirName       q9k_moddir_name
#define Q9X_ModDirWalk       q9k_moddir_walk
#define Q9X_ModDirChild      q9k_moddir_child
#define Q9X_ModDirLookupDir  q9k_moddir_lookup_dir
#define Q9X_ModDirMakeDir    q9k_moddir_make_dir
#define Q9X_ModDirDeleteDir  q9k_moddir_delete_dir

#endif /* Q9X86_MODDIR_H */
