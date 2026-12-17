//-------------------------------------------------------------------------------------------------
// File:         q9k_load.c
//
// Description:  Loading module files. The kernel opens the file through the I/O manager
//               (system-state I/O calls on behalf of the current process), asks for its size
//               (Q$Getstat QStat$Size; devices without a size give it by the first module header),
//               reads the whole file into one memory block, enters every valid module into the
//               directory and links the first one. The block is returned when the last of its
//               modules is unlinked.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Comments: error names instead of numbers, named offsets, wording         | cla
// 26-12-13| 0.12| A file that starts with a module but has none valid reports the error  | cla
//         |     | of that module (Q9_ERR_BMHP ...); Q9_ERR_BMID only for no module at all  |
//---------+-----+--------------------------------------------------------------------------+------

#include "q9k_load.h"
#include "../core/module_format.h"
#include "q9_port.h"
#include "q9k_console.h"
#include "q9errno.h"
#include "q9k_osproc.h"
#include "../core/q9k_string.h"
#include "q9k_svcnum.h"
#include "q9k_sysglob.h"


/* I/O calls and their packed blocks (Q9/x86). */
#define Q$Close        152
#define Q$Getstat      157
#define Q$Open         159
#define Q$Read         160
#define OPEN_NAME      12       /* u32 path name */
#define OPEN_MODE      16       /* u16 access mode */
#define OPEN_PATH      18       /* out: u32 path number */
#define OPEN_SIZE      22
#define GETSTAT_PATH   12       /* u32 path number */
#define GETSTAT_CODE   16       /* u16 status code */
#define GETSTAT_PARAM  18       /* u32 parameter block */
#define GETSTAT_SIZE   22
#define READ_PATH      12       /* u32 path number */
#define READ_BUFFER    16       /* u32 buffer */
#define READ_COUNT     20       /* in/out: u32 byte count */
#define READ_SIZE      24
#define CLOSE_PATH     12
#define CLOSE_SIZE     16
#define QStat$Size        2        /* status code: file size (u32 parameter) */

/* Data modules (Q$Datmod). */
#define DATMOD_NAME_OFFSET 0x58U    /* name right behind the header */
#define DATMOD_EXTRA       0x6DU    /* size = name + data + this */
#define DATMOD_TYLAN       0x0400U  /* type 4 (data), language 0 */

//-------------------------------------------------------------------------------------------------
// Function:     io_call
// Description:  Issue an I/O call from system state with a block of the given size.
// Parameter:    uint8_t *block                   block with the parameters filled in
//               uint16_t code                    function code
//               uint32_t size                    block size
// Return:       uint32_t                         Error code of the I/O manager (QErr$UnkSvc
//                                                without one).
//-------------------------------------------------------------------------------------------------
static uint32_t io_call(uint8_t *block, uint16_t code, uint32_t size)
{
    Q9X_PbPut16(block, Q9X_PB_CODE, code);
    Q9X_PbPut16(block, Q9X_PB_EDITION, Q9X_SVC_EDITION);
    Q9X_PbPut32(block, Q9X_PB_ERROR, 0U);
    Q9X_PbPut32(block, Q9X_PB_PARAMSIZE, size);
    return Q9X_SvcCallSystem(block);
}

//-------------------------------------------------------------------------------------------------
// Function:     read_exact
// Description:  Read count bytes from a path into buffer; short reads are errors.
// Parameter:    uint32_t path                    name or path name
//               uint8_t *buffer                  buffer
//               uint32_t count                   number of entries
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t read_exact(uint32_t path, uint8_t *buffer, uint32_t count)
{
    uint8_t block[READ_SIZE];
    uint32_t error;

    memset(block, 0, sizeof(block));
    Q9X_PbPut32(block, READ_PATH, path);
    Q9X_PbPut32(block, READ_BUFFER, (uint32_t)buffer);
    Q9X_PbPut32(block, READ_COUNT, count);
    error = io_call(block, Q$Read, sizeof(block));
    if (error == Q9_ERR_OK && Q9X_PbGet32(block, READ_COUNT) != count)
        error = Q9_ERR_BMID;
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     file_size
// Description:  Size of an open file by Q$Getstat QStat$Size; for devices without a file size the
//               size field of the first module header is used (that header is then already read
//               into *header).
// Parameter:    uint32_t path                    open path
//               uint8_t *header                  buffer of Q9X_MODULE_HEADER_SIZE bytes
//               uint32_t *size                   receives the size
//               int *used                        receives 1 when the header was read from the path
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BMID or an I/O error.
//-------------------------------------------------------------------------------------------------
static uint32_t file_size(uint32_t path, uint8_t *header, uint32_t *size,
                          int *used)
{
    uint8_t block[GETSTAT_SIZE];
    uint8_t value[4];
    uint32_t error;

    *used = 0;
    memset(block, 0, sizeof(block));
    memset(value, 0, sizeof(value));
    Q9X_PbPut32(block, GETSTAT_PATH, path);
    Q9X_PbPut16(block, GETSTAT_CODE, QStat$Size);
    Q9X_PbPut32(block, GETSTAT_PARAM, (uint32_t)value);
    error = io_call(block, Q$Getstat, sizeof(block));
    if (error == Q9_ERR_OK) {
        *size = Q9X_PbGet32(value, 0U);
        return Q9_ERR_OK;
    }
    if (error != Q9_ERR_UNKSVC)
        return error;
    error = read_exact(path, header, Q9X_MODULE_HEADER_SIZE);
    if (error != Q9_ERR_OK)
        return error;
    if (Q9X_PbGet16(header, Q9X_MH_SYNC) != Q9X_MODULE_SYNC)
        return Q9_ERR_BMID;
    *size = Q9X_PbGet32(header, Q9X_MH_SIZE);
    *used = 1;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     enter_modules
// Description:  Enter the modules of a loaded block into the directory: valid modules one after
//               another from the start; a module already known is skipped.
// Parameter:    uint8_t *data                    start of the loaded block
//               uint32_t size                    size of the block in bytes
//               Q9X_ModDirEntry **first          receives the entry of the first module (new or
//                                                known)
//               uint32_t *refused                receives the error of the first module when it
//                                                could not be entered, else Q9_ERR_OK
// Return:       uint32_t                         Number of modules entered, or 0.
//-------------------------------------------------------------------------------------------------
static uint32_t enter_modules(uint8_t *data, uint32_t size,
                              Q9X_ModDirEntry **first, uint32_t *refused)
{
    uint32_t offset = 0U;
    uint32_t entered = 0U;

    *first = NULL;
    *refused = Q9_ERR_OK;
    while (offset <= size && size - offset >= Q9X_MODULE_HEADER_SIZE &&
           Q9X_PbGet16(data + offset, Q9X_MH_SYNC) == Q9X_MODULE_SYNC) {
        const uint8_t *module = data + offset;
        uint32_t module_size = Q9X_PbGet32(module, Q9X_MH_SIZE);
        Q9X_ModDirEntry *entry = NULL;
        uint32_t error = Q9X_ModDirInsert(&Q9X_g.moddir, module,
                                          size - offset, &entry);

        if (error == Q9_ERR_OK) {
            ++entered;
        } else if (error == Q9_ERR_KWNMOD) {
            (void)Q9X_ModDirFind(&Q9X_g.moddir,
                                 (const char *)(module +
                                     Q9X_PbGet32(module, Q9X_MH_NAME)),
                                 (uint16_t)(module[Q9X_MH_TYLAN + 1U]),
                                 &entry);
        } else {
            if (offset == 0U)
                *refused = error;
            break;
        }
        if (*first == NULL)
            *first = entry;
        if (module_size == 0U || module_size > size - offset)
            break;
        offset += module_size;
    }
    return entered;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_LoadModuleFile
// Description:  Load all modules of a file into one memory block, enter them into the module
//               directory and link the first one (*first). A module that is already known is
//               linked instead of the copy from the file.
// Parameter:    const char *path                 name or path name
//               uint16_t mode                    mode
//               Q9X_ModDirEntry **first          receives the first module, linked
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t load_file(const char *path, uint16_t mode,
                          Q9X_ModDirEntry **first, const char *expected, uint16_t type)
{
    uint8_t block[OPEN_SIZE];
    uint8_t header[Q9X_MODULE_HEADER_SIZE];
    uint8_t close_block[CLOSE_SIZE];
    uint32_t refused = Q9_ERR_OK;
    uint32_t handle;
    uint32_t size = 0U;
    size_t granted;
    void *memory = NULL;
    int have_header = 0;
    uint32_t error;

    *first = NULL;
    /* Without read or exec bit, the file is looked
     * up in the execution directory. */
    if ((mode & (Q9X_FAM_READ | Q9X_FAM_EXEC)) == 0U)
        mode = Q9X_FAM_EXEC;
    memset(block, 0, sizeof(block));
    Q9X_PbPut32(block, OPEN_NAME, (uint32_t)path);
    Q9X_PbPut16(block, OPEN_MODE, mode);
    error = io_call(block, Q$Open, sizeof(block));
    if (error != Q9_ERR_OK)
        return error;
    handle = Q9X_PbGet32(block, OPEN_PATH);

    error = file_size(handle, header, &size, &have_header);
    if (error == Q9_ERR_OK && size < Q9X_MODULE_HEADER_SIZE + 2U)
        error = Q9_ERR_BMID;
    if (error == Q9_ERR_OK) {
        granted = size;
        error = Q9X_ArenaAlloc(&Q9X_g.arena, &granted, &memory);
    }
    if (error == Q9_ERR_OK) {
        uint32_t done = 0U;

        if (have_header) {
            memcpy(memory, header, Q9X_MODULE_HEADER_SIZE);
            done = Q9X_MODULE_HEADER_SIZE;
        }
        error = read_exact(handle, (uint8_t *)memory + done, size - done);
    }
    memset(close_block, 0, sizeof(close_block));
    Q9X_PbPut32(close_block, CLOSE_PATH, handle);
    (void)io_call(close_block, Q$Close, sizeof(close_block));
    if (error != Q9_ERR_OK) {
        if (memory != NULL)
            (void)Q9X_ArenaFree(&Q9X_g.arena, memory, granted);
        return error;
    }

    /* Automatic system bindings must match a single complete module.
     * Check before directory insertion so a misnamed file cannot replace
     * another resident module. Q$Load still accepts ordinary groups. */
    if (expected != NULL) {
        Q9X_ModuleInfo info;
        size_t length = strlen(expected) + 1U;
        if (Q9X_ValidateModule(memory, size, &info) != Q9X_MODULE_OK ||
            info.size != size || info.type != type ||
            info.language != (type == Q9X_MT_DESCRIPTOR ? 0U : 1U) ||
            info.exec_offset < Q9A_MODULE_HEADER || info.exec_offset >= size - 4U ||
            length > size - info.name_offset ||
            memcmp((uint8_t *)memory + info.name_offset, expected, length) ||
            !q9_module_integrity(memory, size, Q9X_MODULE_SYNC)) {
            (void)Q9X_ArenaFree(&Q9X_g.arena, memory, granted);
            return Q9_ERR_BMID;
        }
    }
    if ((Q9X_PbGet16(memory, Q9X_MH_TYLAN) & 255U) == 1U &&
        Q9X_PortLoadNative(memory, size, (uint32_t)granted, first, &error))
        return error;
    if (enter_modules((uint8_t *)memory, size, first, &refused) == 0U) {
        (void)Q9X_ArenaFree(&Q9X_g.arena, memory, granted);
    } else {
        Q9X_ModDirSetGroup(&Q9X_g.moddir, (uint8_t *)memory,
                           (uint32_t)granted);
    }
    // Q9_ERR_BMID means "no module" (a caller such as the shell may then take the file as a
    // procedure file). A file that starts with a module sync word but whose first module is
    // invalid reports that module's error; with an intact sync word a failed header check is a
    // header error.
    if (*first == NULL && refused != Q9_ERR_OK)
        return refused == Q9_ERR_BMID ? Q9_ERR_BMHP : refused;
    if (*first == NULL)
        return Q9_ERR_BMID;
    return Q9X_ModDirLinkEntry(&Q9X_g.moddir, *first);
}

uint32_t Q9X_LoadModuleFile(const char *path, uint16_t mode,
                            Q9X_ModDirEntry **first)
{
    return load_file(path, mode, first, NULL, 0U);
}

uint32_t Q9X_LoadSystemFile(const char *path, const char *name, uint16_t type,
                            Q9X_ModDirEntry **entry)
{
    return load_file(path, Q9X_FAM_READ, entry, name, type);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_load
// Description:  Q$Load: load a module file and report the first module (header, execution entry,
//               type/language, attributes/revision).
// Parameter:    uint8_t *block                   parameter block (Q9X_LOAD_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BPADDR or the error of the
//                                                loader.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_load(uint8_t *block, void *context)
{
    const char *path = (const char *)Q9X_PbGet32(block, Q9X_LOAD_NAME);
    Q9X_ModDirEntry *entry = NULL;
    uint32_t error;

    (void)context;
    if (path == NULL)
        return Q9_ERR_BPADDR;
#ifdef Q9X_TRACE
    Q9X_KPrintf("Q9X: trace: Q$Load '%s' mode %x block size %u\n", path,
                Q9X_PbGet32(block, Q9X_LOAD_MODE),
                Q9X_PbGet32(block, Q9X_PB_PARAMSIZE));
#endif
    error = Q9X_LoadModuleFile(path,
                               (uint16_t)Q9X_PbGet32(block, Q9X_LOAD_MODE),
                               &entry);
    if (error != Q9_ERR_OK)
        return error;
    Q9X_PbPut32(block, Q9X_LOAD_HEAD, (uint32_t)entry->module);
    Q9X_PbPut32(block, Q9X_LOAD_EXEC,
                (uint32_t)entry->module + entry->info.exec_offset);
    Q9X_PbPut16(block, Q9X_LOAD_TYLAN,
                (uint16_t)((entry->info.type << 8) | entry->info.language));
    Q9X_PbPut16(block, Q9X_LOAD_ATTREV,
                (uint16_t)((entry->info.attributes << 8) | entry->info.revision));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_datmod
// Description:  Q$Datmod: create a data module (type 4) in memory: header with the name right after
//               it (Q9X_MODULE_HEADER_SIZE), data area after the name (4-byte aligned), size = name
//               length + data size + 0x6D, zeroed data; it is entered into the module directory and
//               linked once. Its memory is returned when the last link goes.
// Parameter:    uint8_t *block                   parameter block (Q9X_DATMOD_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BNAM (no name, or a path),
//                                                Q9_ERR_KWNMOD, memory or header errors.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_datmod(uint8_t *block, void *context)
{
    const char *name = (const char *)Q9X_PbGet32(block, Q9X_DATMOD_NAME);
    uint32_t data_size = Q9X_PbGet32(block, Q9X_DATMOD_SIZE);
    const Q9X_Process *current = Q9X_g.sched.current;
    Q9X_ModDirEntry *entry = NULL;
    uint32_t length = 0U;
    uint32_t module_size;
    uint32_t exec;
    uint16_t parity = 0U;
    size_t granted;
    void *memory = NULL;
    uint8_t *mod;
    uint32_t error;
    uint32_t i;

    (void)context;
    if (name == NULL || name[0] == '/')
        return Q9_ERR_BNAM;
    while (name[length] != '\0' && name[length] != ' ' && length < 64U)
        ++length;
    if (length == 0U || data_size > 0x10000000U)
        return Q9_ERR_BNAM;
    module_size = length + data_size + DATMOD_EXTRA;
    exec = (length + DATMOD_NAME_OFFSET + 4U) & ~3U;

    granted = module_size;
    error = Q9X_ArenaAlloc(&Q9X_g.arena, &granted, &memory);
    if (error != Q9_ERR_OK)
        return error;
    mod = (uint8_t *)memory;
    memset(mod, 0, granted);
    Q9X_PbPut16(mod, Q9X_MH_SYNC, Q9X_MODULE_SYNC);
    Q9X_PbPut16(mod, Q9X_MH_SYSREV, 2U);
    Q9X_PbPut32(mod, Q9X_MH_SIZE, module_size);
    Q9X_PbPut32(mod, Q9X_MH_OWNER, current->os_data != NULL
                ? Q9X_PbGet32(current->os_data, Q9X_PDA_USER) : 0U);
    Q9X_PbPut32(mod, Q9X_MH_NAME, DATMOD_NAME_OFFSET);
    Q9X_PbPut16(mod, Q9X_MH_ACCESS, Q9X_PbGet16(block, Q9X_DATMOD_PERM));
    Q9X_PbPut16(mod, Q9X_MH_TYLAN, DATMOD_TYLAN);
    Q9X_PbPut16(mod, Q9X_MH_ATTREV, Q9X_PbGet16(block, Q9X_DATMOD_ATTREV));
    Q9X_PbPut16(mod, Q9X_MH_EDIT, 1U);
    Q9X_PbPut32(mod, Q9X_MH_EXEC, exec);
    memcpy(mod + DATMOD_NAME_OFFSET, name, length);
    for (i = 0U; i < Q9X_MH_PARITY; i += 2U)
        parity ^= Q9X_PbGet16(mod, i);
    Q9X_PbPut16(mod, Q9X_MH_PARITY, (uint16_t)~parity);

    error = Q9X_ModDirInsert(&Q9X_g.moddir, mod, module_size, &entry);
    if (error != Q9_ERR_OK) {
        (void)Q9X_ArenaFree(&Q9X_g.arena, memory, granted);
        return error;
    }
    Q9X_ModDirSetGroup(&Q9X_g.moddir, mod, (uint32_t)granted);
    error = Q9X_ModDirLinkEntry(&Q9X_g.moddir, entry);
    if (error != Q9_ERR_OK)
        return error;
    Q9X_PbPut16(block, Q9X_DATMOD_TYLAN, DATMOD_TYLAN);
    Q9X_PbPut32(block, Q9X_DATMOD_EXEC, (uint32_t)mod + exec);
    Q9X_PbPut32(block, Q9X_DATMOD_HEAD, (uint32_t)mod);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     release_group
// Description:  Directory release hook: give a loaded block back to the arena.
// Parameter:    uint8_t *group                   memory block of the file
//               uint32_t size                    size in bytes
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void release_group(uint8_t *group, uint32_t size)
{
    Q9X_PortReleaseNative(group);
    (void)Q9X_ArenaFree(&Q9X_g.arena, group, size);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_LoadInstall
// Description:  Install Q$Load and the release hook of the module directory.
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_LoadInstall(void)
{
    Q9X_g.moddir.release = release_group;
    (void)Q9X_SvcSet(&Q9X_g.svc, Q9X_SVC_USER | Q9X_SVC_SYSTEM, Q9_SVC_LOAD,
                     (uint32_t)svc_load, 0U, Q9X_KERNEL_SERVICE_TAG,
                     Q9X_SVC_EDITION, Q9X_SVC_EDITION);
    /* Q$Datmod accepts block editions 1 and 2 (2 adds the memory type). */
    (void)Q9X_SvcSet(&Q9X_g.svc, Q9X_SVC_USER | Q9X_SVC_SYSTEM, Q9_SVC_DATMOD,
                     (uint32_t)svc_datmod, 0U, Q9X_KERNEL_SERVICE_TAG,
                     Q9X_SVC_EDITION, 2U);
}
