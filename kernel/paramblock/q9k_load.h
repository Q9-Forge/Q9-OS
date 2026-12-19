//-------------------------------------------------------------------------------------------------
// File:         q9k_load.h
//
// Description:  Loading module files through the I/O manager (Q$Load and the fallback of Q$Fork to
//               the execution directory).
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

#ifndef Q9X86_LOAD_H
#define Q9X86_LOAD_H

#include "../core/q9k_moddir.h"

/* Access modes of Q$Open used by the loader. */
#define Q9X_FAM_READ  0x0001U   /* read */
#define Q9X_FAM_EXEC  0x0004U   /* search the execution directory */

/*
 * Load all modules of a file into one memory block, enter them into the
 * module directory and link the first one (*first). A module that is
 * already known is linked instead of the copy from the file.
 */
uint32_t Q9X_LoadModuleFile(const char *path, uint16_t mode,
                            Q9X_ModDirEntry **first);

/* Link a single CRC-checked native module of the requested identity. */
uint32_t Q9X_LoadSystemFile(const char *path, const char *name, uint16_t type,
                            Q9X_ModDirEntry **entry);

/* Install Q$Load and the release hook of the module directory. */
void Q9X_LoadInstall(void);

#endif /* Q9X86_LOAD_H */
