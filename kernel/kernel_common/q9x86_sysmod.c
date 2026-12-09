//-------------------------------------------------------------------------------------------------
// File:         q9x86_sysmod.c
//
// Description:  Start of system modules (I/O manager, extension modules) the way the Q9/x86 kernel
//               does it at coldstart: link, build the static storage, call the entry point.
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

#include "q9x86_console.h"
#include "q9x86_port.h"
#include "q9x86_errno.h"
#include "q9x86_sysglob.h"

#define NAME_MAX_LENGTH  32U    /* longest module name in a list */
#define MIN_STATICS      16U    /* static storage of a module without data */

//-------------------------------------------------------------------------------------------------
// Function:     start_module
// Description:  Start one system module: link it, allocate and initialize its static storage
//               (initialized data, relocation) and call its entry point with EAX = system globals
//               and EBX = static storage. The storage stays allocated for the life of the system.
// Parameter:    const char *name                 module name
// Return:       uint32_t                         Q9_ERR_OK, the link/memory error, Q9_ERR_BMID for
//                                                a bad data image, or the non-zero result of the
//                                                module's entry point.
//-------------------------------------------------------------------------------------------------
static uint32_t start_module(const char *name)
{
    Q9X_ModDirEntry *entry = NULL;
    uint8_t *statics;
    size_t size;
    uint32_t error;

    error = Q9X_ModDirLink(&Q9X_g.moddir, name, Q9X_MT_ANY, &entry);
    if (error != Q9_ERR_OK)
        return error;

    size = entry->info.data_size < MIN_STATICS ? MIN_STATICS
                                               : entry->info.data_size;
    statics = Q9X_KAlloc(size);
    if (statics == NULL) {
        (void)Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
        return Q9_ERR_MEMFUL;
    }
    if (Q9X_ApplyRelocations(entry->module, entry->info.size, statics,
                             entry->info.data_size, (uint32_t)entry->module,
                             (uint32_t)statics) != Q9X_MODULE_OK) {
        (void)Q9X_ArenaFree(&Q9X_g.arena, statics, size);
        (void)Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
        return Q9_ERR_BMID;
    }
    return Q9X_NativeModuleEntry(
        (uint32_t)entry->module + entry->info.exec_offset,
        statics + entry->info.data_bias, Q9X_g.os_globals);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_ModuleStartList
// Description:  Start every module named in a blank-separated list (the format of the module lists
//               in the init module). A missing module is skipped; a module that reports an error
//               is logged and left linked.
// Parameter:    const char *names                list of module names, may be empty
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_ModuleStartList(const char *names)
{
    char name[NAME_MAX_LENGTH + 1U];

    while (*names != '\0') {
        uint32_t length = 0U;
        uint32_t error;

        /* Cut the next name out of the list. */
        while (*names == ' ')
            ++names;
        while (*names != '\0' && *names != ' ') {
            if (length < NAME_MAX_LENGTH)
                name[length++] = *names;
            ++names;
        }
        if (length == 0U)
            break;
        name[length] = '\0';

        error = start_module(name);
        if (error == Q9_ERR_OK) {
#if !Q9X_CFG_QUIET_BOOT
            Q9X_KPrintf("Q9X: system module '%s' started\n", name);
#endif
        } else if (error == Q9_ERR_MNF) {
#if !Q9X_CFG_QUIET_BOOT
            Q9X_KPrintf("Q9X: system module '%s' not found, skipped\n", name);
#endif
        } else {
            Q9X_KPrintf("Q9X: system module '%s' failed (error %u)\n", name,
                        error);
        }
    }
}
