//-------------------------------------------------------------------------------------------------
// File:         q9k_svc.c
//
// Description:  Shared 32-bit Q9 system-call services. The target CPU adapter supplies the service
//               entry vector and native-code memory checks. Function codes and parameter blocks
//               follow the shared 32-bit Q9 service ABI (q9k_svcnum.h).
// Owner:        cla / afoe
// Version:      0.14
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Named constants instead of numbers                                       | cla
// 26-11-25| 0.12| Comments: error names instead of numbers, named offsets, wording         | cla
// 26-11-27| 0.13| Q$Chkmem checks the memory of user-state processes                      | afoe
// 26-11-27| 0.14| No switch inside services entered through the globals (sys_calls)      | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "q9k_alarm.h"
#include "q9k_console.h"
#include "q9_port.h"
#include "q9k_debug.h"
#include "q9errno.h"
#include "q9k_event.h"
#include "q9k_info.h"
#include "q9k_irqtab.h"
#include "q9k_load.h"
#include "q9k_lock.h"
#include "q9k_mdnode.h"
#include "q9k_sema.h"
#include "q9k_module.h"
#include "q9k_osproc.h"
#include "q9k_string.h"
#include "q9k_sysglob.h"
#include "q9k_task.h"
#include "q9k_svcnum.h"

#define CONWRITE_MAX     1024U          /* longest text of one console write */
#define KERNEL_SERVICE_TAG 0x51395356U  /* "VS9Q": slot holds a C handler */
#define SLEEP_FRACTION   0x80000000U    /* Q$Sleep: time is in 1/256 seconds */
#define SLEEP_FRAC_BITS  8U             /* Q$Sleep: bits of the 1/256 s fraction */
#define SLEEP_FRAC_ONE   256U           /* Q$Sleep: fractions per second */
#define IO_SERVICE_FIRST 0x80U          /* lowest I/O service number (counted separately) */
#define NAME_BUFFER      64U            /* longest module name + 1 */
#define CHKMEM_WRITE     0x02U          /* Q$Chkmem mode bit: write access */

/*
 * Note: all segments are flat and there is no memory protection yet, so
 * pointer arguments (also from user-state callers) are used as they
 * are. Address validation has to come with paging/memory protection.
 */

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
// Function:     parse_name
// Description:  Take a module name or module path: name characters and '/', up to the first other
//               character ("echo x" -> "echo"). The module directory walks the path; its first
//               element that is no directory is the module name, so IOMan links the descriptor of
//               "/r0/CMDS/x" this way ("r0"). A path longer than the buffer is cut: the walk stops
//               before its end anyway.
// Parameter:    const char *path                 name or path name
//               char *buffer                     receives the name, NUL-terminated
//               uint32_t size                    size of the buffer
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_BNAM (empty, or a plain name
//                                                that is too long).
//-------------------------------------------------------------------------------------------------
static uint32_t parse_name(const char *path, char *buffer, uint32_t size)
{
    uint32_t length = 0U;
    int slash = 0;

    while (name_char(path[length]) || path[length] == '/') {
        if (length + 1U >= size) {
            if (!slash)
                return Q9_ERR_BNAM;
            break;
        }
        if (path[length] == '/')
            slash = 1;
        buffer[length] = path[length];
        ++length;
    }
    buffer[length] = '\0';
    return length == 0U ? Q9_ERR_BNAM : Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_prsnam
// Description:  Q$Prsnam: parse the first element of a path name. A leading '/' is skipped; the
//               element consists of name characters and must contain at least one letter or digit.
//               Reports the length, the delimiter after it and the start of the element.
// Parameter:    uint8_t *block                   parameter block (Q9X_PRSNAM_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_BNAM.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_prsnam(uint8_t *block, void *context)
{
    const char *name = (const char *)Q9X_PbGet32(block, Q9X_PRSNAM_NAME);
    uint32_t length = 0U;
    int letter = 0;

    (void)context;
    if (name == NULL)
        return Q9_ERR_BPADDR;
    if (*name == '/')
        ++name;
    Q9X_PbPut32(block, Q9X_PRSNAM_UPDATED, (uint32_t)name);
    while (name_char(name[length])) {
        if (name[length] != '$' && name[length] != '.' && name[length] != '_')
            letter = 1;
        ++length;
    }
    Q9X_PbPut32(block, Q9X_PRSNAM_LENGTH, length);
    block[Q9X_PRSNAM_DELIM] = (uint8_t)(letter ? name[length] : name[0]);
    return letter ? Q9_ERR_OK : Q9_ERR_BNAM;
}

//-------------------------------------------------------------------------------------------------
// Function:     lower
// Description:  Lower-case ASCII letter.
// Parameter:    char c                           character
// Return:       char                             lower-case character
//-------------------------------------------------------------------------------------------------
static char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

//-------------------------------------------------------------------------------------------------
// Function:     wildcard_match
// Description:  Match count pattern characters ('*', '?' wildcards, any case) against a
//               NUL-terminated string.
// Parameter:    const char *pattern              pattern
//               uint32_t count                   number of entries
//               const char *s                    name
// Return:       int                              non-zero on a match
//-------------------------------------------------------------------------------------------------
static int wildcard_match(const char *pattern, uint32_t count, const char *s)
{
    while (count != 0U) {
        if (*pattern == '*') {
            while (count != 0U && *pattern == '*') {
                ++pattern;
                --count;
            }
            if (count == 0U)
                return 1;
            for (; *s != '\0'; ++s)
                if (wildcard_match(pattern, count, s))
                    return 1;
            return 0;
        }
        if (*s == '\0' || (*pattern != '?' && lower(*pattern) != lower(*s)))
            return 0;
        ++pattern;
        ++s;
        --count;
    }
    return *s == '\0';
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_cmpnam
// Description:  Q$Cmpnam: compare a name with a pattern; Q9_ERR_DIFFER when they do not
//               match. [PROVISIONAL] The result field only tells the direction of the first
//               difference without wildcards, and 1 otherwise.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_cmpnam(uint8_t *block, void *context)
{
    const char *string = (const char *)Q9X_PbGet32(block, Q9X_CMPNAM_STRING);
    const char *pattern = (const char *)Q9X_PbGet32(block, Q9X_CMPNAM_PATTERN);
    uint32_t count = Q9X_PbGet32(block, Q9X_CMPNAM_LENGTH);
    uint32_t i;

    (void)context;
    if (string == NULL || pattern == NULL)
        return Q9_ERR_BPADDR;
    Q9X_PbPut32(block, Q9X_CMPNAM_RESULT, 0U);
    if (wildcard_match(pattern, count, string))
        return Q9_ERR_OK;
    for (i = 0U; i < count && pattern[i] != '*' && pattern[i] != '?'; ++i) {
        if (lower(pattern[i]) != lower(string[i])) {
            Q9X_PbPut32(block, Q9X_CMPNAM_RESULT,
                        (uint32_t)((int32_t)lower(pattern[i]) -
                                   (int32_t)lower(string[i])));
            return Q9_ERR_DIFFER;
        }
    }
    Q9X_PbPut32(block, Q9X_CMPNAM_RESULT, 1U);
    return Q9_ERR_DIFFER;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_link
// Description:  Q$Link: find a module by name and type and count one more user. The name may be
//               given as a path ("/t1"), as I/O managers do.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_link(uint8_t *block, void *context)
{
    const char *path = (const char *)Q9X_PbGet32(block, Q9X_LINK_NAME);
    uint16_t type = (uint16_t)(Q9X_PbGet16(block, Q9X_LINK_TYLAN) >> 8);
    char name[NAME_BUFFER];
    Q9X_ModDirEntry *entry = NULL;
    uint32_t error;

    (void)context;
    if (path == NULL)
        return Q9_ERR_BPADDR;
    error = parse_name(path, name, sizeof(name));
    if (error != Q9_ERR_OK)
        return error;
    error = Q9X_ModDirLink(&Q9X_g.moddir, name, type, &entry);
    if (error != Q9_ERR_OK)
        return error;
    Q9X_PbPut32(block, Q9X_LINK_HEAD, (uint32_t)entry->module);
    Q9X_PbPut32(block, Q9X_LINK_EXEC,
                (uint32_t)entry->module + entry->info.exec_offset);
    Q9X_PbPut16(block, Q9X_LINK_TYLAN,
                (uint16_t)((entry->info.type << 8) | entry->info.language));
    Q9X_PbPut16(block, Q9X_LINK_ATTREV,
                (uint16_t)((entry->info.attributes << 8) | entry->info.revision));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_unlink
// Description:  Q$Unlink: drop one link of the module at the given address.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_unlink(uint8_t *block, void *context)
{
    const uint8_t *module = (const uint8_t *)Q9X_PbGet32(block, Q9X_UNLINK_HEAD);
    Q9X_ModDirEntry *entry = Q9X_ModDirAt(&Q9X_g.moddir, module);

    (void)context;
    if (entry == NULL)
        return Q9_ERR_MNF;
    return Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_unload
// Description:  Q$Unload: drop one link of a module given by name (and optionally by type), as the
//               unlink utility does. Boot modules stay in the directory.
// Parameter:    uint8_t *block                   parameter block (Q9X_UNLOAD_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BPADDR, Q9_ERR_BNAM or
//                                                Q9_ERR_MNF.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_unload(uint8_t *block, void *context)
{
    const char *path = (const char *)Q9X_PbGet32(block, Q9X_UNLOAD_NAME);
    uint16_t type = (uint16_t)(Q9X_PbGet16(block, Q9X_UNLOAD_TYLAN) >> 8);
    char name[NAME_BUFFER];
    Q9X_ModDirEntry *entry = NULL;
    uint32_t error;

    (void)context;
    if (path == NULL)
        return Q9_ERR_BPADDR;
    error = parse_name(path, name, sizeof(name));
    if (error != Q9_ERR_OK)
        return error;
    error = Q9X_ModDirFind(&Q9X_g.moddir, name, type, &entry);
    if (error != Q9_ERR_OK)
        return error;
    return Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
}

//-------------------------------------------------------------------------------------------------
// Function:     slink_release
// Description:  Release library slot of the caller (an empty name or module 0).
// Parameter:    Q9X_Process *cur                 calling process
//               int16_t slot                     slot number
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void slink_release(Q9X_Process *cur, int16_t slot)
{
    /* The data area goes back and the tables in the
     * process data are cleared. */
    if (cur->lib_mem[slot] != NULL &&
        Q9X_ProcMemRemove(Q9X_TaskOwner(cur), cur->lib_mem[slot],
                          cur->lib_mem_size[slot]) == Q9_ERR_OK)
        (void)Q9X_ArenaFree(&Q9X_g.arena, cur->lib_mem[slot],
                            cur->lib_mem_size[slot]);
    cur->lib_mem[slot] = NULL;
    cur->lib_mem_size[slot] = 0U;
    if (cur->libs[slot] != NULL)
        (void)Q9X_ModDirUnlink(&Q9X_g.moddir,
                               (Q9X_ModDirEntry *)cur->libs[slot]);
    cur->libs[slot] = NULL;
    if (cur->os_data != NULL) {
        Q9X_PbPut32(cur->os_data, Q9X_PDA_LIB_MODULES + 4U * (uint32_t)slot, 0U);
        Q9X_PbPut32(cur->os_data, Q9X_PDA_LIB_STATICS + 4U * (uint32_t)slot, 0U);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     slink_install
// Description:  Common part of Q$Slink and Q$Slinkm: install a linked library in a slot of the
//               caller, with its data and stack area as process memory, initialised like
//               Q$Initdata. On failure the link is dropped again.
// Parameter:    Q9X_Process *cur                 calling process
//               int16_t slot                     free library slot
//               Q9X_ModDirEntry *entry           linked library module
//               uint32_t *exec                   receives the execution entry
//               uint32_t *data                   receives the data pointer (with bias)
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_PERMIT, Q9_ERR_BMID or a memory
//                                                error.
//-------------------------------------------------------------------------------------------------
static uint32_t slink_install(Q9X_Process *cur, int16_t slot,
                              Q9X_ModDirEntry *entry, uint32_t *exec,
                              uint32_t *data)
{
    size_t size;
    void *memory = NULL;
    uint32_t error;

    if ((entry->info.attributes & Q9X_MA_SUPSTAT) != 0U &&
        Q9X_PbGet32(entry->module, Q9X_MH_OWNER) != 0U) {
        (void)Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
        return Q9_ERR_PERMIT;
    }

    /* Data and stack of the library, owned by the process. */
    size = (size_t)entry->info.data_size + entry->info.stack_size;
    if (size != 0U) {
        Q9X_Process *owner = Q9X_TaskOwner(cur);

        error = Q9X_ArenaAlloc(&Q9X_g.arena, &size, &memory);
        if (error == Q9_ERR_OK) {
            error = Q9X_ProcMemAdd(owner, memory, size);
            if (error != Q9_ERR_OK)
                (void)Q9X_ArenaFree(&Q9X_g.arena, memory, size);
        }
        if (error != Q9_ERR_OK) {
            (void)Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
            return error;
        }
        memset(memory, 0, size);
        if (Q9X_ApplyRelocations(entry->module, entry->info.size,
                                 (uint8_t *)memory, entry->info.data_size,
                                 (uint32_t)entry->module,
                                 (uint32_t)memory) != Q9X_MODULE_OK) {
            if (Q9X_ProcMemRemove(owner, memory, size) == Q9_ERR_OK)
                (void)Q9X_ArenaFree(&Q9X_g.arena, memory, size);
            (void)Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
            return Q9_ERR_BMID;
        }
        cur->lib_mem[slot] = memory;
        cur->lib_mem_size[slot] = size;
    } else {
        memory = cur->memory;
    }
    cur->libs[slot] = entry;
    *exec = (uint32_t)entry->module + entry->info.exec_offset;
    *data = (uint32_t)memory + entry->info.data_bias;
    if (cur->os_data != NULL) {
        Q9X_PbPut32(cur->os_data, Q9X_PDA_LIB_MODULES + 4U * (uint32_t)slot,
                    (uint32_t)entry->module);
        Q9X_PbPut32(cur->os_data, Q9X_PDA_LIB_STATICS + 4U * (uint32_t)slot,
                    *data);
    }
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_slink
// Description:  Q$Slink: link a subroutine library (module type 2) to library slot 0..15 of the
//               caller. Its data and stack area becomes memory of the process and is initialized
//               like Q$Initdata; the caller gets the execution entry, the data pointer (with bias)
//               and the module. An empty name releases the slot. Q9 rules: slot out of range or in
//               use Q9_ERR_SLOT; a supervisor-state library must belong to the superuser
//               (Q9_ERR_PERMIT).
// Parameter:    uint8_t *block                   parameter block (Q9X_SLINK_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK or an error code.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_slink(uint8_t *block, void *context)
{
    int16_t slot = (int16_t)Q9X_PbGet16(block, Q9X_SLINK_NUMBER);
    const char *path = (const char *)Q9X_PbGet32(block, Q9X_SLINK_NAME);
    Q9X_Process *cur = Q9X_g.sched.current;
    Q9X_ModDirEntry *entry = NULL;
    char name[NAME_BUFFER];
    uint32_t exec = 0U;
    uint32_t data = 0U;
    uint32_t error;

    (void)context;
    Q9X_PbPut32(block, Q9X_SLINK_HEAD, 0U);
    if (slot < 0 || slot >= (int16_t)Q9X_PROC_LIBS)
        return Q9_ERR_SLOT;
    if (path == NULL || *path == '\0') {
        slink_release(cur, slot);
        return Q9_ERR_OK;
    }
    if (cur->libs[slot] != NULL)
        return Q9_ERR_SLOT;
    error = parse_name(path, name, sizeof(name));
    if (error == Q9_ERR_OK)
        error = Q9X_ModDirLink(&Q9X_g.moddir, name, Q9X_MT_SUBROUTINE, &entry);
    if (error == Q9_ERR_MNF) {
        /* Load it from the execution directory. */
        error = Q9X_LoadModuleFile(path, Q9X_FAM_EXEC, &entry);
        if (error == Q9_ERR_UNKSVC)      /* no I/O manager */
            error = Q9_ERR_MNF;
        if (error == Q9_ERR_OK && entry->info.type != Q9X_MT_SUBROUTINE) {
            (void)Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
            error = Q9_ERR_MNF;
        }
    }
    if (error == Q9_ERR_OK)
        error = slink_install(cur, slot, entry, &exec, &data);
    if (error != Q9_ERR_OK)
        return error;
    Q9X_PbPut32(block, Q9X_SLINK_EXEC, exec);
    Q9X_PbPut32(block, Q9X_SLINK_DATA, data);
    Q9X_PbPut32(block, Q9X_SLINK_HEAD, (uint32_t)entry->module);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     module_at
// Description:  The module whose header is at the given address, as Q$Linkm, Q$Slinkm and Q$Chainm
//               need it: exactly a module start in the directory, with a valid sync word and
//               header parity at that address.
// Parameter:    const uint8_t *module            address of the module header
// Return:       Q9X_ModDirEntry *                Directory entry or NULL.
//-------------------------------------------------------------------------------------------------
static Q9X_ModDirEntry *module_at(const uint8_t *module)
{
    Q9X_ModDirEntry *entry;
    Q9X_ModuleInfo info;

    if (module == NULL)
        return NULL;
    entry = Q9X_ModDirAt(&Q9X_g.moddir, module);
    if (entry == NULL || entry->module != module ||
        Q9X_PbGet16(module, Q9X_MH_SYNC) != Q9X_MODULE_SYNC ||
        Q9X_ValidateModule(module, entry->info.size, &info) != Q9X_MODULE_OK)
        return NULL;
    return entry;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_slinkm
// Description:  Q$Slinkm: like Q$Slink with the library given by the address of its module header
//               (packed block: slot, module, entry, data pointer). Module 0 releases the slot.
// Parameter:    uint8_t *block                   parameter block (Q9X_SLINKM_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_SLOT, Q9_ERR_MNF or the error
//                                                of the installation.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_slinkm(uint8_t *block, void *context)
{
    int16_t slot = (int16_t)Q9X_PbGet16(block, Q9X_SLINKM_NUMBER);
    const uint8_t *module = (const uint8_t *)Q9X_PbGet32(block, Q9X_SLINKM_HEAD);
    Q9X_Process *cur = Q9X_g.sched.current;
    Q9X_ModDirEntry *entry;
    uint32_t exec = 0U;
    uint32_t data = 0U;
    uint32_t error;

    (void)context;
    if (slot < 0 || slot >= (int16_t)Q9X_PROC_LIBS)
        return Q9_ERR_SLOT;
    if (module == NULL) {
        slink_release(cur, slot);
        return Q9_ERR_OK;
    }
    if (cur->libs[slot] != NULL)
        return Q9_ERR_SLOT;
    entry = module_at(module);
    if (entry == NULL || entry->info.type != Q9X_MT_SUBROUTINE)
        return Q9_ERR_MNF;
    error = Q9X_ModDirLinkEntry(&Q9X_g.moddir, entry);
    if (error == Q9_ERR_OK)
        error = slink_install(cur, slot, entry, &exec, &data);
    if (error != Q9_ERR_OK)
        return error;
    Q9X_PbPut32(block, Q9X_SLINKM_EXEC, exec);
    Q9X_PbPut32(block, Q9X_SLINKM_DATA, data);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_linkm
// Description:  Q$Linkm: link the module whose header is at the given address (one more link) and
//               report its entry, type/language and attributes/revision. The header must be intact
//               and a module of the directory start there; a type other than 0 must match.
// Parameter:    uint8_t *block                   parameter block (Q9X_LINKM_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_MNF or the error of the link.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_linkm(uint8_t *block, void *context)
{
    Q9X_ModDirEntry *entry =
        module_at((const uint8_t *)Q9X_PbGet32(block, Q9X_LINKM_HEAD));
    uint16_t type = (uint16_t)(Q9X_PbGet16(block, Q9X_LINKM_TYLAN) >> 8);
    uint32_t error;

    (void)context;
    if (entry == NULL || (type != 0U && type != entry->info.type))
        return Q9_ERR_MNF;
    error = Q9X_ModDirLinkEntry(&Q9X_g.moddir, entry);
    if (error != Q9_ERR_OK)
        return error;
    Q9X_PbPut32(block, Q9X_LINKM_EXEC,
                (uint32_t)entry->module + entry->info.exec_offset);
    Q9X_PbPut16(block, Q9X_LINKM_TYLAN,
                (uint16_t)((entry->info.type << 8) | entry->info.language));
    Q9X_PbPut16(block, Q9X_LINKM_ATTREV,
                (uint16_t)((entry->info.attributes << 8) | entry->info.revision));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_fmod
// Description:  Q$Fmod (system state): find a module by name (or module path) and type without
//               linking it; the result is its node in the module directory of the Q9 layout.
// Parameter:    uint8_t *block                   parameter block (Q9X_FMOD_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BPADDR, Q9_ERR_BNAM or
//                                                Q9_ERR_MNF.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_fmod(uint8_t *block, void *context)
{
    const char *path = (const char *)Q9X_PbGet32(block, Q9X_FMOD_NAME);
    uint16_t type = (uint16_t)(Q9X_PbGet16(block, Q9X_FMOD_TYLAN) >> 8);
    char name[NAME_BUFFER];
    Q9X_ModDirEntry *entry = NULL;
    uint32_t error;

    (void)context;
    if (path == NULL)
        return Q9_ERR_BPADDR;
    error = parse_name(path, name, sizeof(name));
    if (error == Q9_ERR_OK)
        error = Q9X_ModDirFind(&Q9X_g.moddir, name, type, &entry);
    if (error != Q9_ERR_OK)
        return error;
    Q9X_PbPut32(block, Q9X_FMOD_ENTRY, (uint32_t)Q9X_MdNodeOf(entry));
    return Q9_ERR_OK;
}

/* ---- trap handlers (Q$Tlink, Q$Tlinkm, trap calls) ------------------------ */

//-------------------------------------------------------------------------------------------------
// Function:     trap_slot
// Description:  Slot of a trap in one of the three tables of the process data.
// Parameter:    uint32_t table                   table
//               uint32_t trap                    trap number 0..15
// Return:       uint32_t                         offset in the process data
//-------------------------------------------------------------------------------------------------
static uint32_t trap_slot(uint32_t table, uint32_t trap)
{
    return table + 4U * trap;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SvcTrapRelease
// Description:  Release the trap handler of one trap of a process: memory back, module unlinked,
//               tables cleared. With call_term the handler's term routine is called first
//               (explicit unlink by the process itself).
// Parameter:    Q9X_Process *p                   process
//               uint32_t trap                    trap number 0..15
//               int call_term                    non-zero: call the term routine of the module
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_SvcTrapRelease(Q9X_Process *p, uint32_t trap, int call_term)
{
    Q9X_ModDirEntry *entry = (Q9X_ModDirEntry *)p->traps[trap];
    uint32_t memory;

    if (entry == NULL)
        return;
    if (call_term && p->os_data != NULL &&
        Q9X_PbGet32(entry->module, Q9X_MH_TERM) != 0U)
        Q9X_NativeTrapSetup((uint32_t)entry->module +
                            Q9X_PbGet32(entry->module, Q9X_MH_TERM),
                            Q9X_PbGet32(p->os_data,
                                        trap_slot(Q9X_PDA_TRAP_STATICS, trap)),
                            trap, Q9X_PbGet32(p->os_data, Q9X_PDA_STATICS), 0U);
    if (p->os_data != NULL) {
        memory = Q9X_PbGet32(p->os_data, trap_slot(Q9X_PDA_TRAP_MEMORY, trap));
        if (memory != 0U && p->trap_sizes[trap] != 0U &&
            Q9X_ProcMemRemove(p, (void *)memory, p->trap_sizes[trap]) == Q9_ERR_OK)
            (void)Q9X_ArenaFree(&Q9X_g.arena, (void *)memory,
                                p->trap_sizes[trap]);
        Q9X_PbPut32(p->os_data, trap_slot(Q9X_PDA_TRAP_MODULES, trap), 0U);
        Q9X_PbPut32(p->os_data, trap_slot(Q9X_PDA_TRAP_STATICS, trap), 0U);
        Q9X_PbPut32(p->os_data, trap_slot(Q9X_PDA_TRAP_MEMORY, trap), 0U);
    }
    (void)Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
    p->traps[trap] = NULL;
    p->trap_sizes[trap] = 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     trap_attach
// Description:  Common part of Q$Tlink and Q$Tlinkm once the module is linked: Q9 rules
//               (supervisor-state module of the superuser), its memory (data + stack + extra;
//               without any it works on the statics of the process), tables in the process data,
//               init routine.
// Parameter:    uint32_t trap                    trap number 0..15, slot free
//               Q9X_ModDirEntry *entry           linked module directory entry (unlinked again on
//                                                error)
//               uint32_t extra                   additional memory wanted by the caller
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_ITRAP (not a trap handler),
//                                                Q9_ERR_PERMIT, memory or module errors.
//-------------------------------------------------------------------------------------------------
static uint32_t trap_attach(uint32_t trap, Q9X_ModDirEntry *entry,
                            uint32_t extra)
{
    Q9X_Process *cur = Q9X_g.sched.current;
    size_t size = (size_t)entry->info.data_size + entry->info.stack_size + extra;
    uint32_t base = Q9X_PbGet32(cur->os_data, Q9X_PDA_STATICS);
    uint32_t error = Q9_ERR_OK;
    void *memory = NULL;

    if ((entry->info.attributes & Q9X_MA_SUPSTAT) == 0U)
        error = Q9_ERR_ITRAP;
    else if (Q9X_PbGet16(entry->module, Q9X_MH_OWNER) != 0U)
        error = Q9_ERR_PERMIT;
    if (error == Q9_ERR_OK && size != 0U) {
        error = Q9X_ArenaAlloc(&Q9X_g.arena, &size, &memory);
        if (error == Q9_ERR_OK) {
            error = Q9X_ProcMemAdd(cur, memory, size);
            if (error != Q9_ERR_OK)
                (void)Q9X_ArenaFree(&Q9X_g.arena, memory, size);
        }
        if (error == Q9_ERR_OK) {
            memset(memory, 0, size);
            if (Q9X_ApplyRelocations(entry->module, entry->info.size,
                                     (uint8_t *)memory, entry->info.data_size,
                                     (uint32_t)entry->module,
                                     (uint32_t)memory) != Q9X_MODULE_OK) {
                (void)Q9X_ProcMemRemove(cur, memory, size);
                (void)Q9X_ArenaFree(&Q9X_g.arena, memory, size);
                error = Q9_ERR_BMID;
            }
        }
        base = (uint32_t)memory;
    }
    if (error != Q9_ERR_OK) {
        (void)Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
        return error;
    }
    cur->traps[trap] = entry;
    cur->trap_sizes[trap] = memory != NULL ? size : 0U;
    Q9X_PbPut32(cur->os_data, trap_slot(Q9X_PDA_TRAP_MEMORY, trap),
                (uint32_t)memory);
    Q9X_PbPut32(cur->os_data, trap_slot(Q9X_PDA_TRAP_MODULES, trap),
                (uint32_t)entry->module);
    Q9X_PbPut32(cur->os_data, trap_slot(Q9X_PDA_TRAP_STATICS, trap),
                base + entry->info.data_bias);
    if (Q9X_PbGet32(entry->module, Q9X_MH_INIT) != 0U)
        Q9X_NativeTrapSetup((uint32_t)entry->module +
                            Q9X_PbGet32(entry->module, Q9X_MH_INIT),
                            base + entry->info.data_bias, trap, extra,
                            Q9X_PbGet32(cur->os_data, Q9X_PDA_STATICS));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_tlink
// Description:  Q$Tlink: link a trap handler module (type 0x0B) by name to trap 0..15 of the
//               caller; when it is not in memory it is loaded from the execution directory. An
//               empty name releases the trap.
// Parameter:    uint8_t *block                   parameter block (Q9X_TLINK_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_ITRAP (bad number, trap in use,
//                                                not a handler), Q9_ERR_PERMIT or the error of the
//                                                link or load.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_tlink(uint8_t *block, void *context)
{
    uint32_t trap = Q9X_PbGet16(block, Q9X_TLINK_TRAP);
    const char *path = (const char *)Q9X_PbGet32(block, Q9X_TLINK_NAME);
    Q9X_Process *cur = Q9X_g.sched.current;
    Q9X_ModDirEntry *entry = NULL;
    char name[NAME_BUFFER];
    uint32_t error;

    (void)context;
    Q9X_PbPut32(block, Q9X_TLINK_HEAD, 0U);
    if (trap >= Q9X_PROC_TRAPS || cur->os_data == NULL)
        return Q9_ERR_ITRAP;
    if (path == NULL || *path == '\0') {
        Q9X_SvcTrapRelease(cur, trap, 1);
        return Q9_ERR_OK;
    }
    if (cur->traps[trap] != NULL)
        return Q9_ERR_ITRAP;
    error = parse_name(path, name, sizeof(name));
    if (error == Q9_ERR_OK)
        error = Q9X_ModDirLink(&Q9X_g.moddir, name, Q9X_MT_TRAPLIB, &entry);
    if (error == Q9_ERR_MNF) {
        error = Q9X_LoadModuleFile(path, Q9X_FAM_EXEC, &entry);
        if (error == Q9_ERR_UNKSVC)      /* no I/O manager: nothing to load */
            error = Q9_ERR_MNF;
    }
    if (error == Q9_ERR_OK)
        error = trap_attach(trap, entry, Q9X_PbGet32(block, Q9X_TLINK_MEMSIZE));
    if (error != Q9_ERR_OK)
        return error;
    Q9X_PbPut32(block, Q9X_TLINK_HEAD, (uint32_t)entry->module);
    Q9X_PbPut32(block, Q9X_TLINK_EXEC,
                (uint32_t)entry->module + entry->info.exec_offset);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_tlinkm
// Description:  Q$Tlinkm: like Q$Tlink with the module given by its address; address 0 releases
//               the trap.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_tlinkm(uint8_t *block, void *context)
{
    uint32_t trap = Q9X_PbGet16(block, Q9X_TLINKM_TRAP);
    const uint8_t *module = (const uint8_t *)Q9X_PbGet32(block, Q9X_TLINKM_HEAD);
    Q9X_Process *cur = Q9X_g.sched.current;
    Q9X_ModDirEntry *entry;
    uint32_t error;

    (void)context;
    if (trap >= Q9X_PROC_TRAPS || cur->os_data == NULL)
        return Q9_ERR_ITRAP;
    if (module == NULL) {
        Q9X_SvcTrapRelease(cur, trap, 1);
        return Q9_ERR_OK;
    }
    if (cur->traps[trap] != NULL)
        return Q9_ERR_ITRAP;
    entry = Q9X_ModDirAt(&Q9X_g.moddir, module);
    if (entry == NULL)
        return Q9_ERR_MNF;
    error = Q9X_ModDirLinkEntry(&Q9X_g.moddir, entry);
    if (error == Q9_ERR_OK)
        error = trap_attach(trap, entry, Q9X_PbGet32(block, Q9X_TLINKM_MEMSIZE));
    if (error != Q9_ERR_OK)
        return error;
    Q9X_PbPut32(block, Q9X_TLINKM_EXEC,
                (uint32_t)entry->module + entry->info.exec_offset);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     tcall_trap
// Description:  Trap call (INT 0xFE followed by the words trap number and function number): a
//               linked handler is called in system state and its EAX returned; execution continues
//               behind the two words. Without a handler the program's own "uninitialised trap"
//               entry (module header field Q9X_MH_EXCPT) is entered with the trap/function words
//               and the address of the INT instruction on its stack, so that it can link the
//               handler and repeat the call; without such an entry EAX is Q9_ERR_BADVEC. A trap
//               number above 15 gives QErr$ITrap in EAX.
// Parameter:    Q9X_TrapFrame *frame             register frame of the caller
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void tcall_trap(Q9X_TrapFrame *frame)
{
    Q9X_Process *cur = Q9X_g.sched.current;
    const uint8_t *code = (const uint8_t *)frame->eip;
    uint32_t trap = Q9X_PbGet16(code, 0U);
    uint32_t words = Q9X_PbGet32(code, 0U);
    const uint8_t *primary;
    uint32_t entry;

    frame->eip += 4U;
    if (trap >= Q9X_PROC_TRAPS || cur->os_data == NULL) {
        frame->eax = Q9_ERR_ITRAP;
        return;
    }
    if (cur->traps[trap] != NULL) {
        const Q9X_ModDirEntry *handler = (const Q9X_ModDirEntry *)cur->traps[trap];

        Q9X_NativeTrap((uint32_t)handler->module + handler->info.exec_offset,
                       Q9X_PbGet32(cur->os_data,
                                   trap_slot(Q9X_PDA_TRAP_STATICS, trap)),
                       frame, words);
        return;
    }
    primary = (const uint8_t *)Q9X_PbGet32(cur->os_data, Q9X_PDA_MODULE);
    entry = primary != NULL ? Q9X_PbGet32(primary, Q9X_MH_EXCPT) : 0U;
    if (entry == 0U || (frame->cs & 3U) == 0U) {
        /* [PROVISIONAL] System-state callers are not served here yet
         * (the frame would have to be moved); nothing is known to need it. */
        frame->eax = Q9_ERR_BADVEC;
        return;
    }
    frame->user_esp -= 8U;
    Q9X_PbPut32((uint8_t *)frame->user_esp, 0U, words);
    Q9X_PbPut32((uint8_t *)frame->user_esp, 4U, (uint32_t)code - 2U);
    frame->eip = (uint32_t)primary + entry;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_permit
// Description:  Q$Permit, Q$Protect: without memory protection nothing to do.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_permit(uint8_t *block, void *context)
{
    (void)block;
    (void)context;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     is_program
// Description:  Program module in object code (type/language $0101), as forks need.
// Parameter:    const Q9X_ModDirEntry *entry     module directory entry
// Return:       int                              non-zero for a program module
//-------------------------------------------------------------------------------------------------
static int is_program(const Q9X_ModDirEntry *entry)
{
    return entry->info.type == Q9X_MT_PROGRAM && entry->info.language == 1U;
}

//-------------------------------------------------------------------------------------------------
// Function:     link_program
// Description:  Find the program a fork or chain names: a program module in memory, otherwise the
//               file in the execution directory (Q$Open with the exec mode). The result is linked
//               once.
// Parameter:    const char *path                 name or path name
//               uint16_t type                    module type wanted, 0 = any
//               Q9X_ModDirEntry **entry          receives the linked entry
// Return:       uint32_t                         Q9_ERR_OK or the error of the link or load.
//-------------------------------------------------------------------------------------------------
static uint32_t link_program(const char *path, uint16_t type,
                             Q9X_ModDirEntry **entry)
{
    char name[NAME_BUFFER];
    uint32_t error;

    if (path == NULL)
        return Q9_ERR_BPADDR;
    error = parse_name(path, name, sizeof(name));
    if (error == Q9_ERR_OK)
        error = Q9X_ModDirLink(&Q9X_g.moddir, name, type, entry);
    if (error != Q9_ERR_OK && error != Q9_ERR_MNF)
        return error;
    if (error == Q9_ERR_OK && !is_program(*entry)) {
        (void)Q9X_ModDirUnlink(&Q9X_g.moddir, *entry);
        return Q9_ERR_NEMOD;
    }
    if (error == Q9_ERR_MNF) {
        error = Q9X_LoadModuleFile(path, Q9X_FAM_EXEC, entry);
        if (error == Q9_ERR_UNKSVC)      /* no I/O manager: nothing to load */
            error = Q9_ERR_MNF;
    }
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_fork
// Description:  Q$Fork: create a child process from a module; the parameter area is copied into
//               the child's memory, the I/O manager hands over the paths.
// Parameter:    uint8_t *block                   parameter block (Q9X_FORK_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK or the error of the link, load or fork.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_fork(uint8_t *block, void *context)
{
    uint16_t priority = Q9X_PbGet16(block, Q9X_FORK_PRIORITY);
    Q9X_Process *current = Q9X_g.sched.current;
    Q9X_ModDirEntry *entry = NULL;
    uint16_t child = 0U;
    uint32_t error;

    (void)context;
    error = link_program((const char *)Q9X_PbGet32(block, Q9X_FORK_NAME),
                         (uint16_t)(Q9X_PbGet16(block, Q9X_FORK_TYLAN) >> 8),
                         &entry);
    if (error != Q9_ERR_OK)
        return error;
    if (priority == 0U)
        priority = current->priority;
    error = Q9X_TaskForkModule(entry, priority,
                         (const uint8_t *)Q9X_PbGet32(block, Q9X_FORK_PARAMS),
                         Q9X_PbGet32(block, Q9X_FORK_PARSIZE),
                         Q9X_PbGet32(block, Q9X_FORK_MEMSIZE),
                         Q9X_PbGet16(block, Q9X_FORK_PATHS),
                         Q9X_PbGet16(block, Q9X_FORK_ORPHAN) != 0U
                             ? 0U : current->id,
                         &child);
    if (error == Q9_ERR_OK)
        Q9X_PbPut32(block, Q9X_FORK_PROCID, child);
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_chain
// Description:  Q$Chain: continue the calling process with another program. On success the call
//               does not return: the block lay in the old image, so no status is written and the
//               caller's frame starts the new program.
// Parameter:    uint8_t *block                   parameter block (Q9X_CHAIN_*)
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9X_SVC_NO_STATUS on success, otherwise the error
//                                                (caller resumes).
//-------------------------------------------------------------------------------------------------
static uint32_t svc_chain(uint8_t *block, void *context)
{
    Q9X_ModDirEntry *entry = NULL;
    uint32_t error;

    if (context == NULL)
        return Q9_ERR_PARAM;
    error = link_program((const char *)Q9X_PbGet32(block, Q9X_CHAIN_NAME),
                         (uint16_t)(Q9X_PbGet16(block, Q9X_CHAIN_TYLAN) >> 8),
                         &entry);
    if (error != Q9_ERR_OK)
        return error;
    error = Q9X_TaskChain(entry, Q9X_PbGet16(block, Q9X_CHAIN_PRIORITY),
                          (const uint8_t *)Q9X_PbGet32(block, Q9X_CHAIN_PARAMS),
                          Q9X_PbGet32(block, Q9X_CHAIN_PARSIZE),
                          Q9X_PbGet32(block, Q9X_CHAIN_MEMSIZE),
                          Q9X_PbGet16(block, Q9X_CHAIN_PATHS),
                          (Q9X_TrapFrame *)context);
    if (error == Q9_ERR_OK)
        Q9X_DebugChained(Q9X_g.sched.current, (Q9X_TrapFrame *)context);
    return error == Q9_ERR_OK ? Q9X_SVC_NO_STATUS : error;
}

static int from_user_state(const void *context);

//-------------------------------------------------------------------------------------------------
// Function:     svc_chainm
// Description:  Q$Chainm: like Q$Chain, with the program given by the address of a module in the
//               directory instead of its name (the block has the same layout up to the parameter
//               size; no type field).
// Parameter:    uint8_t *block                   parameter block (Q9X_CHAIN_*, module header at
//                                                Q9X_CHAIN_NAME)
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9X_SVC_NO_STATUS on success, Q9_ERR_MNF (no
//                                                module there), Q9_ERR_NEMOD (not a program) or
//                                                the chain error.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_chainm(uint8_t *block, void *context)
{
    const uint8_t *module = (const uint8_t *)Q9X_PbGet32(block, Q9X_CHAIN_NAME);
    Q9X_ModDirEntry *entry;
    uint32_t error;

    if (context == NULL)
        return Q9_ERR_PARAM;
    entry = Q9X_ModDirAt(&Q9X_g.moddir, module);
    if (entry == NULL || entry->module != module)
        return Q9_ERR_MNF;
    if (!is_program(entry))
        return Q9_ERR_NEMOD;
    error = Q9X_ModDirLinkEntry(&Q9X_g.moddir, entry);
    if (error != Q9_ERR_OK)
        return error;
    error = Q9X_TaskChain(entry, Q9X_PbGet16(block, Q9X_CHAIN_PRIORITY),
                          (const uint8_t *)Q9X_PbGet32(block, Q9X_CHAIN_PARAMS),
                          Q9X_PbGet32(block, Q9X_CHAIN_PARSIZE),
                          Q9X_PbGet32(block, Q9X_CHAIN_MEMSIZE),
                          Q9X_PbGet16(block, Q9X_CHAIN_PATHS),
                          (Q9X_TrapFrame *)context);
    if (error == Q9_ERR_OK)
        Q9X_DebugChained(Q9X_g.sched.current, (Q9X_TrapFrame *)context);
    return error == Q9_ERR_OK ? Q9X_SVC_NO_STATUS : error;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_mem
// Description:  Q$Mem: report or shrink the data memory area of the calling process: size 0
//               reports the size; a smaller size gives back the end of the area unless the
//               caller's stack pointer lies in that end; growing is not possible (the area is one
//               block). The size is rounded up to the allocation granule. Out: size and the end
//               address of the area.
// Parameter:    uint8_t *block                   parameter block (Q9X_MEM_PTR out, Q9X_MEM_SIZE
//                                                in/out)
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_NORAM (larger than the area),
//                                                Q9_ERR_DELSP (would remove the caller's stack) or
//                                                Q9_ERR_PARAM (no data area).
//-------------------------------------------------------------------------------------------------
static uint32_t svc_mem(uint8_t *block, void *context)
{
    Q9X_Process *p = Q9X_TaskOwner(Q9X_g.sched.current);
    const Q9X_TrapFrame *frame = (const Q9X_TrapFrame *)context;
    uint32_t want = Q9X_PbGet32(block, Q9X_MEM_SIZE);
    uint32_t base = (uint32_t)p->memory;
    uint32_t size = (uint32_t)p->memory_size;

    if (p->memory == NULL || frame == NULL)
        return Q9_ERR_PARAM;
    want = (want + (Q9X_ARENA_GRANULE - 1U)) & ~(Q9X_ARENA_GRANULE - 1U);
    if (want != 0U && want != size) {
        uint32_t sp = from_user_state(context) ? frame->user_esp : frame->cr0;

        if (want > size)
            return Q9_ERR_NORAM;
        if (sp > base + want && sp <= base + size)
            return Q9_ERR_DELSP;
        if (Q9X_ArenaFree(&Q9X_g.arena, (void *)(base + want), size - want)
                != Q9_ERR_OK)
            return Q9_ERR_PARAM;
        p->memory_size = want;
        size = want;
        if (p->os_data != NULL)
            Q9X_PbPut32(p->os_data, Q9X_PDA_MEM_TABLE + 12U, size);
    }
    Q9X_PbPut32(block, Q9X_MEM_SIZE, size);
    Q9X_PbPut32(block, Q9X_MEM_PTR, base + size);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_forkm
// Description:  Q$Forkm: create a child process from a module given by its address (the shell
//               links a command first and then forks it this way). The module gets one more link,
//               held by the child.
// Parameter:    uint8_t *block                   Q$Forkm parameter block (Q9X_FORK_* /
//                                                Q9X_FORKM_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_MNF (no module at that address)
//                                                or the fork error.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_forkm(uint8_t *block, void *context)
{
    const uint8_t *module = (const uint8_t *)Q9X_PbGet32(block, Q9X_FORKM_HEAD);
    uint16_t priority = Q9X_PbGet16(block, Q9X_FORK_PRIORITY);
    Q9X_Process *current = Q9X_g.sched.current;
    Q9X_ModDirEntry *entry = Q9X_ModDirAt(&Q9X_g.moddir, module);
    uint16_t child = 0U;
    uint32_t error;

    (void)context;
    if (entry == NULL)
        return Q9_ERR_MNF;
    error = Q9X_ModDirLinkEntry(&Q9X_g.moddir, entry);
    if (error != Q9_ERR_OK)
        return error;
    if (priority == 0U)
        priority = current->priority;
    error = Q9X_TaskForkModule(entry, priority,
                               (const uint8_t *)Q9X_PbGet32(block, Q9X_FORK_PARAMS),
                               Q9X_PbGet32(block, Q9X_FORK_PARSIZE),
                               Q9X_PbGet32(block, Q9X_FORK_MEMSIZE),
                               Q9X_PbGet16(block, Q9X_FORK_PATHS),
                               Q9X_PbGet16(block, Q9X_FORKM_ORPHAN) != 0U
                                   ? 0U : current->id,
                               &child);
    if (error == Q9_ERR_OK)
        Q9X_PbPut32(block, Q9X_FORK_PROCID, child);
    return error;
}

static int from_user_state(const void *context);

//-------------------------------------------------------------------------------------------------
// Function:     svc_wait
// Description:  Q$Wait: wait for a child to end (results are written by the task layer). A call
//               from user state unmasks signals; a signal that is already waiting ends the wait at
//               once (child ID 0).
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_wait(uint8_t *block, void *context)
{
    if (from_user_state(context)) {
        (void)Q9X_TaskSignalMask(0U);
        Q9X_g.sched.current->wake_pending = 0U;     /* dropped here */
        if (Q9X_g.sched.current->signal_count != 0U) {
            Q9X_PbPut32(block, Q9X_WAIT_CHILD, 0U);
            Q9X_PbPut32(block, Q9X_WAIT_STATUS, 0U);
            return Q9_ERR_OK;
        }
    }
    return Q9X_TaskWait(block, 0U);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_waitpid
// Description:  Service 93, operation 0: wait for the end of one given child; child ID and status
//               come back as with Q$Wait. Signals are unmasked; a signal (already queued or
//               arriving) ends the wait with Q9_ERR_WAITSIG and the signal number in the block.
//               Operation 1 asks for a signal (block +20) when the child ends, operation 2
//               withdraws that (see Q9X_TaskChildNotify).
// Parameter:    uint8_t *block                   parameter block (Q9X_WAITPID_*)
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_IPRCID (no such child),
//                                                Q9_ERR_WAITSIG, Q9_ERR_PERMIT or Q9_ERR_PARAM
//                                                (other operation).
//-------------------------------------------------------------------------------------------------
static uint32_t svc_waitpid(uint8_t *block, void *context)
{
    uint32_t child = Q9X_PbGet32(block, Q9X_WAITPID_CHILD);
    uint32_t op = Q9X_PbGet32(block, Q9X_WAITPID_OP);
    Q9X_Process *current = Q9X_g.sched.current;

    if (child == 0U)
        return Q9_ERR_IPRCID;
    if (op == 1U || op == 2U)
        return Q9X_TaskChildNotify(child, op,
                                   Q9X_PbGet32(block, Q9X_WAITPID_SIGNAL),
                                   (Q9X_TrapFrame *)context);
    if (op != 0U)
        return Q9_ERR_PARAM;
    Q9X_PbPut32(block, Q9X_WAITPID_SIGNAL, 0U);
    if (from_user_state(context)) {
        (void)Q9X_TaskSignalMask(0U);
        current->wake_pending = 0U;
        if (current->signal_count != 0U) {
            Q9X_PbPut32(block, Q9X_WAIT_CHILD, 0U);
            Q9X_PbPut32(block, Q9X_WAIT_STATUS, 0U);
            Q9X_PbPut32(block, Q9X_WAITPID_SIGNAL,
                        current->signals[current->signal_count - 1U]);
            return Q9_ERR_WAITSIG;
        }
    }
    return Q9X_TaskWait(block, child);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_allprc
// Description:  Q$Allprc (system state): allocate a process descriptor that never runs; ID and
//               descriptor come back.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_allprc(uint8_t *block, void *context)
{
    uint16_t id = 0U;
    uint8_t *desc = NULL;
    uint32_t error;

    (void)context;
    error = Q9X_TaskAllocDesc(&id, &desc);
    if (error == Q9_ERR_OK) {
        Q9X_PbPut32(block, Q9X_ALLPRC_ID, id);
        Q9X_PbPut32(block, Q9X_ALLPRC_DESC, (uint32_t)desc);
    }
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_retpd
// Description:  Q$Retpd (system state): return a descriptor from Q$Allprc.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_retpd(uint8_t *block, void *context)
{
    (void)context;
    return Q9X_TaskReturnDesc(Q9X_PbGet32(block, Q9X_ALLPRC_ID));
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_exit
// Description:  Q$Exit: terminate the caller; it never runs again. A debugged process stops for
//               its debugger instead, which ends it with Q$Dexit.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_exit(uint8_t *block, void *context)
{
    uint32_t status = Q9X_PbGet32(block, Q9X_EXIT_STATUS);

    (void)context;
    if (!Q9X_DebugExit(Q9X_g.sched.current, status))
        Q9X_TaskExitCurrent(status);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     dfork
// Description:  Common part of Q$Dfork and Q$Dforkm: fork a program the caller may debug (see
//               Q9X_DebugMayDebug); the child waits for the caller in the state DEBUG, its first
//               registers are in the register buffer.
// Parameter:    uint8_t *block                   parameter block (Q9X_DFORK_*)
//               Q9X_ModDirEntry *entry           linked program module (the link passes to the
//                                                child)
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_NEMOD, Q9_ERR_PERMIT or the
//                                                error of the fork.
//-------------------------------------------------------------------------------------------------
static uint32_t dfork(uint8_t *block, Q9X_ModDirEntry *entry)
{
    Q9X_Process *current = Q9X_g.sched.current;
    uint16_t priority = Q9X_PbGet16(block, Q9X_DFORK_PRIORITY);
    uint16_t child = 0U;
    uint32_t error;

    error = is_program(entry) ? Q9X_DebugMayDebug(entry, current)
                              : Q9_ERR_NEMOD;
    if (error != Q9_ERR_OK) {
        (void)Q9X_ModDirUnlink(&Q9X_g.moddir, entry);
        return error;
    }
    if (priority == 0U)
        priority = current->priority;
    Q9X_DebugForkRequest(Q9X_PbGet32(block, Q9X_DFORK_REGS),
                         Q9X_PbGet32(block, Q9X_DFORK_FREGS));
    error = Q9X_TaskForkModule(entry, priority,
                               (const uint8_t *)Q9X_PbGet32(block, Q9X_DFORK_PARAMS),
                               Q9X_PbGet32(block, Q9X_DFORK_PARSIZE),
                               Q9X_PbGet32(block, Q9X_DFORK_MEMSIZE),
                               Q9X_PbGet16(block, Q9X_DFORK_PATHS),
                               current->id, &child);
    Q9X_DebugForkDone();
    if (error == Q9_ERR_OK)
        Q9X_PbPut32(block, Q9X_DFORK_PROCID, child);
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_dfork
// Description:  Q$Dfork: fork a program by name under the caller's control.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_dfork(uint8_t *block, void *context)
{
    Q9X_ModDirEntry *entry = NULL;
    uint32_t error;

    (void)context;
    error = link_program((const char *)Q9X_PbGet32(block, Q9X_DFORK_NAME),
                         (uint16_t)(Q9X_PbGet16(block, Q9X_DFORK_TYLAN) >> 8),
                         &entry);
    return error != Q9_ERR_OK ? error : dfork(block, entry);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_dforkm
// Description:  Q$Dforkm: the same with the program given by its module address.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_dforkm(uint8_t *block, void *context)
{
    Q9X_ModDirEntry *entry =
        module_at((const uint8_t *)Q9X_PbGet32(block, Q9X_DFORK_NAME));
    uint32_t error;

    (void)context;
    if (entry == NULL)
        return Q9_ERR_MNF;
    error = Q9X_ModDirLinkEntry(&Q9X_g.moddir, entry);
    return error != Q9_ERR_OK ? error : dfork(block, entry);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_thcreate
// Description:  Service 25: create a thread of the caller (block editions 1 and 2).
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_thcreate(uint8_t *block, void *context)
{
    (void)context;
    return Q9X_TaskThreadCreate(block, Q9X_PbGet16(block, Q9X_PB_EDITION));
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_thexit
// Description:  Service 30: end the calling thread.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_thexit(uint8_t *block, void *context)
{
    (void)context;
    return Q9X_TaskThreadExit(Q9X_PbGet32(block, Q9X_THX_STATUS));
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_thctl
// Description:  Service 42: thread control.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_thctl(uint8_t *block, void *context)
{
    (void)context;
    return Q9X_TaskThreadControl(Q9X_PbGet32(block, Q9X_THCTL_OP),
                                 Q9X_PbGet32(block, Q9X_THCTL_ID),
                                 Q9X_PbGet32(block, Q9X_THCTL_PTR));
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_send
// Description:  Q$Send: send a signal to a process.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_send(uint8_t *block, void *context)
{
    uint32_t process_id = Q9X_PbGet32(block, Q9X_SEND_PROCID);

    if (process_id > Q9X_PID_MAX)
        return Q9_ERR_IPRCID;
    return Q9X_TaskSend((uint16_t)process_id,
                        Q9X_PbGet32(block, Q9X_SEND_SIGNAL),
                        (Q9X_TrapFrame *)context);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_icpt
// Description:  Q$Icpt: set the signal intercept routine (0 = none) and its data.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_icpt(uint8_t *block, void *context)
{
    (void)context;
    return Q9X_TaskIntercept(Q9X_PbGet32(block, Q9X_ICPT_FUNCTION),
                             Q9X_PbGet32(block, Q9X_ICPT_DATA));
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_rte
// Description:  Q$Rte: leave the intercept routine; does not return to the caller.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9X_SVC_NO_STATUS or Q9_ERR_PARAM
//-------------------------------------------------------------------------------------------------
static uint32_t svc_rte(uint8_t *block, void *context)
{
    (void)block;
    (void)context;
    return Q9X_TaskReturnFromIntercept();
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_sigmask
// Description:  Q$Sigmask: raise, lower or clear the signal mask level of the caller.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_sigmask(uint8_t *block, void *context)
{
    (void)context;
    return Q9X_TaskSignalMask(Q9X_PbGet32(block, Q9X_SIGMASK_MODE));
}

static int from_user_state(const void *context);

//-------------------------------------------------------------------------------------------------
// Function:     svc_sleep
// Description:  Q$Sleep: suspend the caller. 0 = until a signal arrives; with bit 31 set the time
//               is given in 1/256 seconds, otherwise in ticks; one tick from user state only
//               gives up the time slice. When the caller runs again the block holds the
//               remaining ticks and the signal that ended the sleep (0 for the wake-up signal),
//               written by Q9X_TaskSwitch. The system process does not sleep (result 0).
// Parameter:    uint8_t *block                   parameter block (Q9X_SLEEP_*)
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK
//-------------------------------------------------------------------------------------------------
static uint32_t svc_sleep(uint8_t *block, void *context)
{
    Q9X_Process *cur = Q9X_g.sched.current;
    uint32_t ticks = Q9X_PbGet32(block, Q9X_SLEEP_TICKS);

    Q9X_PbPut32(block, Q9X_SLEEP_SIGNAL, 0U);
    if (cur == Q9X_g.sched.idle)
        return Q9_ERR_OK;                /* the system process does not sleep */
    if ((ticks & SLEEP_FRACTION) != 0U) {
        /* 1/256 s -> ticks, rounded up; at least one tick. */
        uint32_t fraction = ticks & ~SLEEP_FRACTION;
        uint32_t seconds = fraction >> SLEEP_FRAC_BITS;
        uint32_t hz = Q9X_g.init.ticks_per_second;

        ticks = seconds * hz
                + ((fraction & (SLEEP_FRAC_ONE - 1U)) * hz + SLEEP_FRAC_ONE - 1U) / SLEEP_FRAC_ONE;
        if (ticks == 0U)
            ticks = 1U;
        Q9X_PbPut32(block, Q9X_SLEEP_TICKS, ticks);
    }
    if (from_user_state(context)) {
        /* Sleeping unmasks signals, and a signal
         * that is already waiting, or a wake-up signal that came while
         * the caller was not blocked, ends the sleep before it starts
         * (time left unchanged, the last queued signal reported). */
        (void)Q9X_TaskSignalMask(0U);
        if (cur->signal_count != 0U || cur->wake_pending != 0U) {
            cur->wake_pending = 0U;
            Q9X_PbPut32(block, Q9X_SLEEP_SIGNAL, cur->signal_count != 0U
                        ? cur->signals[cur->signal_count - 1U] : 0U);
            return Q9_ERR_OK;
        }
    }
    if (ticks == 1U && from_user_state(context)) {
        /* Give up the slice only; the caller stays active. [PROVISIONAL]
         * In system state it sleeps one tick instead: services run with
         * interrupts disabled and are not preempted here, so a driver
         * polling with one tick would never let the interrupt in. */
        Q9X_PbPut32(block, Q9X_SLEEP_TICKS, 0U);
        Q9X_g.sched.resched = 1U;
        return Q9_ERR_OK;
    }
    cur->sleep_block = block;
    cur->sleep_until = ticks != 0U ? Q9X_g.sched.ticks + ticks : 0U;
    cur->sleep_signal = 0U;
    Q9X_SchedSleep(&Q9X_g.sched, cur, ticks);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_id
// Description:  Q$Id: report ID, priority, age, scheduling constant and group.user (as set by
//               Q$Suser) of the caller.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_id(uint8_t *block, void *context)
{
    const Q9X_Process *current = Q9X_g.sched.current;

    (void)context;
    Q9X_PbPut32(block, Q9X_ID_PROCID, current->id);
    Q9X_PbPut16(block, Q9X_ID_PRIORITY, current->priority);
    Q9X_PbPut16(block, Q9X_ID_AGE, current->age);
    Q9X_PbPut32(block, Q9X_ID_SCHEDULE,
                (uint32_t)current->priority + current->age);
    Q9X_PbPut32(block, Q9X_ID_USER, current->os_data != NULL
                ? Q9X_PbGet32(current->os_data, Q9X_PDA_USER) : 0U);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     from_user_state
// Description:  Non-zero when the register frame belongs to a user-state caller.
// Parameter:    const void *context              register frame of the caller
// Return:       int                              non-zero for user state
//-------------------------------------------------------------------------------------------------
static int from_user_state(const void *context)
{
    return context != NULL && (((const Q9X_TrapFrame *)context)->cs & 3U) != 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_srqmem
// Description:  Q$Srqmem: allocate system memory; the memory type ("color") is ignored because
//               there is only one kind of memory so far. Blocks of a user-state caller are
//               recorded and returned when it ends; blocks of system modules belong to the system
//               (IOMan allocates the I/O data of other processes this way).
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_srqmem(uint8_t *block, void *context)
{
    size_t size = Q9X_PbGet32(block, Q9X_MEM_SIZE);
    void *memory = NULL;
    uint32_t error;

    error = Q9X_ArenaAlloc(&Q9X_g.arena, &size, &memory);
    if (error != Q9_ERR_OK) {
#ifdef Q9X_TRACE
        Q9X_KPrintf("Q9X: trace: Q$Srqmem of %u bytes (type %x) failed\n",
                    Q9X_PbGet32(block, Q9X_MEM_SIZE),
                    Q9X_PbGet32(block, Q9X_PB_P2));
#endif
        return error;
    }
    if (from_user_state(context)) {
        /* Memory of a thread belongs to its process. */
        error = Q9X_ProcMemAdd(Q9X_TaskOwner(Q9X_g.sched.current), memory, size);
        if (error != Q9_ERR_OK) {
            (void)Q9X_ArenaFree(&Q9X_g.arena, memory, size);
            return error;
        }
    }
    Q9X_PbPut32(block, Q9X_MEM_PTR, (uint32_t)memory);
    Q9X_PbPut32(block, Q9X_MEM_SIZE, (uint32_t)size);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_srtmem
// Description:  Q$Srtmem: return system memory. A user-state caller can only return whole blocks
//               it obtained itself with Q$Srqmem. Size 0 returns nothing and succeeds (SPF does
//               this).
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_srtmem(uint8_t *block, void *context)
{
    void *memory = (void *)Q9X_PbGet32(block, Q9X_MEM_PTR);
    size_t size = Q9X_PbGet32(block, Q9X_MEM_SIZE);
    uint32_t error;

    if (size == 0U)
        return Q9_ERR_OK;
    size = (size + (Q9X_ARENA_GRANULE - 1U)) & ~(size_t)(Q9X_ARENA_GRANULE - 1U);
    if (from_user_state(context)) {
        error = Q9X_ProcMemRemove(Q9X_TaskOwner(Q9X_g.sched.current), memory,
                                  size);
        if (error != Q9_ERR_OK)
            return error;
    }
    return Q9X_ArenaFree(&Q9X_g.arena, memory, size);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_findpd
// Description:  Q$Findpd (system state): process ID -> process descriptor.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_findpd(uint8_t *block, void *context)
{
    uint32_t id = Q9X_PbGet32(block, Q9X_FINDPD_ID);
    Q9X_Process *process;

    (void)context;
    process = id > Q9X_PID_MAX ? NULL : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)id);
    if (process == NULL || process->os_desc == NULL)
        return Q9_ERR_IPRCID;
    Q9X_PbPut32(block, Q9X_FINDPD_DESC, (uint32_t)process->os_desc);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     in_range
// Description:  Whether a memory range lies completely inside a block.
// Parameter:    uint32_t addr                    start of the range
//               uint32_t size                    its size (not 0)
//               const void *base                 start of the block (NULL = no block)
//               size_t length                    size of the block
// Return:       int                              non-zero when inside
//-------------------------------------------------------------------------------------------------
static int in_range(uint32_t addr, uint32_t size, const void *base, size_t length)
{
    uint32_t start = (uint32_t)base;

    return base != NULL && addr >= start && size <= length && addr - start <= length - size;
}

//-------------------------------------------------------------------------------------------------
// Function:     process_owns
// Description:  Whether a range lies in memory of a process or of its thread group: the data and
//               stack block, blocks from Q$Srqmem (also library data) and thread stacks.
// Parameter:    Q9X_Process *p                   process or thread
//               uint32_t addr                    start of the range
//               uint32_t size                    its size (not 0)
// Return:       int                              non-zero when owned
//-------------------------------------------------------------------------------------------------
static int process_owns(Q9X_Process *p, uint32_t addr, uint32_t size)
{
    Q9X_Process *main = Q9X_TaskOwner(p);
    uint32_t i;

    if (in_range(addr, size, main->memory, main->memory_size))
        return 1;
    for (i = 0U; i < Q9X_PROC_MEMBLOCKS; ++i) {
        if (in_range(addr, size, main->blocks[i].address, main->blocks[i].size))
            return 1;
    }
    if (main->threads == 0U)
        return in_range(addr, size, p->thread_stack, p->thread_stack_size);
    for (i = 1U; i <= Q9X_g.procs.capacity; ++i) {
        Q9X_Process *q = Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)i);

        if (q != NULL && Q9X_TaskOwner(q) == main &&
            in_range(addr, size, q->thread_stack, q->thread_stack_size))
            return 1;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     module_owns
// Description:  Whether a range lies in a module of the module directory: any module may be read,
//               only data modules written.
// Parameter:    uint32_t addr                    start of the range
//               uint32_t size                    its size (not 0)
//               int write                        non-zero for write access
// Return:       int                              non-zero when allowed
//-------------------------------------------------------------------------------------------------
static int module_owns(uint32_t addr, uint32_t size, int write)
{
    const Q9X_ModDir *dir = &Q9X_g.moddir;
    uint32_t i;

    for (i = 0U; i < dir->capacity; ++i) {
        const Q9X_ModDirEntry *e = &dir->entries[i];

        if (e->module != NULL && in_range(addr, size, e->module, e->info.size) &&
            (!write || e->info.type == Q9X_MT_DATA))
            return 1;
    }
    if (!write && Q9X_NativeReadable(addr, size))
        return 1;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_chkmem
// Description:  Q$Chkmem: check that a process may access a memory range. A process in system
//               state may access everything. A process in user state may access its own memory
//               (data and stack, Q$Srqmem blocks, library data, the stacks of its threads), read
//               every module and write data modules. There is no memory protection in hardware
//               yet: the check keeps services (the I/O manager, file managers) from working with
//               a pointer the caller may not use.
// Parameter:    uint8_t *block                   parameter block (Q9X_CHKMEM_*; process
//                                                descriptor 0 = the caller)
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BPADDR or Q9_ERR_IPRCID
//-------------------------------------------------------------------------------------------------
static uint32_t svc_chkmem(uint8_t *block, void *context)
{
    uint32_t size = Q9X_PbGet32(block, Q9X_CHKMEM_SIZE);
    uint32_t mode = Q9X_PbGet16(block, Q9X_CHKMEM_MODE);
    uint32_t addr = Q9X_PbGet32(block, Q9X_CHKMEM_ADDR);
    const uint8_t *desc = (const uint8_t *)Q9X_PbGet32(block, Q9X_CHKMEM_PROC);
    Q9X_Process *p = Q9X_g.sched.current;

    (void)context;
    if (desc != NULL) {
        uint32_t id = Q9X_PbGet32(desc, Q9X_OD_ID);

        p = id > Q9X_PID_MAX ? NULL : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)id);
        if (p == NULL)
            return Q9_ERR_IPRCID;
    }
    if (size == 0U || !p->user_state)
        return Q9_ERR_OK;
    if (process_owns(p, addr, size) || module_owns(addr, size, (mode & CHKMEM_WRITE) != 0U))
        return Q9_ERR_OK;
    return Q9_ERR_BPADDR;
}

//-------------------------------------------------------------------------------------------------
// Function:     move_bytes
// Description:  Copy count bytes; the ranges may overlap.
// Parameter:    uint8_t *to                      destination
//               const uint8_t *from              source
//               uint32_t count                   number of entries
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void move_bytes(uint8_t *to, const uint8_t *from, uint32_t count)
{
    if (to == from || count == 0U)
        return;
    if (to < from || to >= from + count) {
        while (count-- != 0U)
            *to++ = *from++;
    } else {
        to += count;
        from += count;
        while (count-- != 0U)
            *--to = *--from;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_move
// Description:  Q$Move (system state): copy memory.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_move(uint8_t *block, void *context)
{
    (void)context;
    move_bytes((uint8_t *)Q9X_PbGet32(block, Q9X_MOVE_TO),
               (const uint8_t *)Q9X_PbGet32(block, Q9X_MOVE_FROM),
               Q9X_PbGet32(block, Q9X_MOVE_COUNT));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_cpymem
// Description:  Q$Cpymem: copy memory of another process into the caller's memory. All processes
//               share one flat address space, and the process ID is not checked (irqs and devs
//               pass 0 for system memory).
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_cpymem(uint8_t *block, void *context)
{
    (void)context;
    move_bytes((uint8_t *)Q9X_PbGet32(block, Q9X_CPYMEM_TO),
               (const uint8_t *)Q9X_PbGet32(block, Q9X_CPYMEM_FROM),
               Q9X_PbGet32(block, Q9X_CPYMEM_COUNT));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_initdata
// Description:  Q$Initdata: build the static storage of a module the way a fork does (clear, copy
//               initialized data, relocate). The I/O manager uses it for the statics of file
//               managers and drivers; it passes the unbiased storage address and adds the data
//               bias itself.
// Parameter:    uint8_t *block                   parameter block (Q9X_INITDATA_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BMID (bad module), Q9_ERR_BMHP
//                                                (bad header parity).
//-------------------------------------------------------------------------------------------------
static uint32_t svc_initdata(uint8_t *block, void *context)
{
    const uint8_t *module = (const uint8_t *)Q9X_PbGet32(block, Q9X_INITDATA_HEAD);
    uint8_t *data = (uint8_t *)Q9X_PbGet32(block, Q9X_INITDATA_DATA);
    Q9X_ModuleInfo info;
    enum Q9X_ModuleError result;

    (void)context;
    if (module == NULL || data == NULL)
        return Q9_ERR_BPADDR;
    if (Q9X_PbGet16(module, Q9X_MH_SYNC) != Q9X_MODULE_SYNC)
        return Q9_ERR_BMID;
    result = Q9X_ValidateModule(module, Q9X_PbGet32(module, Q9X_MH_SIZE), &info);
    if (result == Q9X_MODULE_BAD_PARITY)
        return Q9_ERR_BMHP;
    if (result != Q9X_MODULE_OK)
        return Q9_ERR_BMID;
    memset(data, 0, info.data_size);
    if (Q9X_ApplyRelocations(module, info.size, data, info.data_size,
                             (uint32_t)module, (uint32_t)data) != Q9X_MODULE_OK)
        return Q9_ERR_BMID;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     sysvar_address
// Description:  Check offset and size of a Q$Getsys/Q$Setsys request (Q9 rules: offset up to the
//               limit, size 1, 2 or 4).
// Parameter:    const uint8_t *block             parameter block (Q9X_SYSVAR_*)
// Return:       uint8_t *                        Address of the variable in the globals block,
//                                                NULL when invalid.
//-------------------------------------------------------------------------------------------------
static uint8_t *sysvar_address(const uint8_t *block)
{
    uint32_t offset = Q9X_PbGet32(block, Q9X_SYSVAR_OFFSET);
    uint32_t size = Q9X_PbGet32(block, Q9X_SYSVAR_SIZE);

    if (Q9X_g.os_globals == NULL || offset > Q9X_OG_SYSVAR_LIMIT ||
        (size != 1U && size != 2U && size != 4U))
        return NULL;
    return Q9X_g.os_globals + offset;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_getsys
// Description:  Q$Getsys: read a variable of the system globals.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_getsys(uint8_t *block, void *context)
{
    const uint8_t *variable = sysvar_address(block);

    (void)context;
    if (variable == NULL)
        return Q9_ERR_PARAM;
    memcpy(block + Q9X_SYSVAR_VALUE, variable,
           Q9X_PbGet32(block, Q9X_SYSVAR_SIZE));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_setsys
// Description:  Q$Setsys: write a variable of the system globals (superuser only). The kernel
//               follows a new maximum age and a new minimum priority.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_setsys(uint8_t *block, void *context)
{
    uint8_t *variable = sysvar_address(block);
    const Q9X_Process *current = Q9X_g.sched.current;

    (void)context;
    if (current->os_data != NULL &&
        Q9X_PbGet16(current->os_data, Q9X_PDA_USER) != 0U)
        return Q9_ERR_PERMIT;
    if (variable == NULL)
        return Q9_ERR_PARAM;
    memcpy(variable, block + Q9X_SYSVAR_VALUE,
           Q9X_PbGet32(block, Q9X_SYSVAR_SIZE));
    if (variable == Q9X_g.os_globals + Q9X_OG_MAX_AGE)
        Q9X_g.sched.max_age = Q9X_PbGet16(Q9X_g.os_globals, Q9X_OG_MAX_AGE);
    if (variable <= Q9X_g.os_globals + Q9X_OG_MIN_PRIORITY + 1U &&
        variable + Q9X_PbGet32(block, Q9X_SYSVAR_SIZE) >
            Q9X_g.os_globals + Q9X_OG_MIN_PRIORITY)
        Q9X_SchedSetMinPriority(&Q9X_g.sched,
                                Q9X_PbGet16(Q9X_g.os_globals,
                                            Q9X_OG_MIN_PRIORITY));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_time
// Description:  Q$Time: system time in seconds and the tick within the second (high word: tick
//               rate), as kept by the clock tick.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_time(uint8_t *block, void *context)
{
    const uint8_t *og = Q9X_g.os_globals;
    uint32_t rate = Q9X_PbGet16(og, Q9X_OG_TICKS_SEC);

    (void)context;
    Q9X_PbPut32(block, Q9X_TIME_SECONDS, Q9X_PbGet32(og, Q9X_OG_SECONDS));
    Q9X_PbPut32(block, Q9X_TIME_TICKS,
                (rate << 16) + rate - Q9X_PbGet16(og, Q9X_OG_TICKS_LEFT));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_stime
// Description:  Q$Stime: set the system time (superuser). The kernel runs its own clock from the
//               start, there is no tick driver to start.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_stime(uint8_t *block, void *context)
{
    const Q9X_Process *current = Q9X_g.sched.current;

    (void)context;
    if (current->os_data != NULL &&
        Q9X_PbGet16(current->os_data, Q9X_PDA_USER) != 0U)
        return Q9_ERR_PERMIT;
    uint32_t seconds = Q9X_PbGet32(block, Q9X_TIME_SECONDS);
    if (Q9X_g.rtc != NULL) {
        uint32_t error = Q9X_g.rtc(Q9X_RTC_WRITE, &seconds);
        if (error != Q9_ERR_OK)
            return error;
    }
    Q9X_OsGlobalsPut32(Q9X_OG_SECONDS, seconds);
    Q9X_OsGlobalsPut16(Q9X_OG_TICKS_LEFT,
                       Q9X_PbGet16(Q9X_g.os_globals, Q9X_OG_TICKS_SEC));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_sprior
// Description:  Q$Sprior: set priority (and age) of a process. Only the superuser or the owner of
//               the process may do it; anyone else gets "illegal process ID".
// Parameter:    uint8_t *block                   parameter block (Q9X_SPRIOR_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_IPRCID.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_sprior(uint8_t *block, void *context)
{
    uint32_t id = Q9X_PbGet32(block, Q9X_SPRIOR_ID);
    const Q9X_Process *current = Q9X_g.sched.current;
    Q9X_Process *target;
    uint32_t user;

    (void)context;
    target = id > Q9X_PID_MAX ? NULL : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)id);
    if (target == NULL || target->os_data == NULL)
        return Q9_ERR_IPRCID;
    user = current->os_data != NULL
        ? Q9X_PbGet32(current->os_data, Q9X_PDA_USER) : 0U;
    if ((user & Q9X_OWNER_USER_MASK) != 0U &&
        user != Q9X_PbGet32(target->os_data, Q9X_PDA_USER))
        return Q9_ERR_IPRCID;
    target->priority = Q9X_PbGet16(block, Q9X_SPRIOR_PRIORITY);
    target->age = target->priority;
    if (target->os_desc != NULL) {
        Q9X_PbPut16(target->os_desc, Q9X_OD_PRIORITY, target->priority);
        Q9X_PbPut16(target->os_desc, Q9X_OD_AGE, target->age);
    }
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     caller_is_superuser
// Description:  Non-zero when the caller is the superuser (user number 0), the Q9 rule for
//               Q$Aproc, Q$Sspd and Q$Sysdbg.
// Parameter:    void                             no parameter
// Return:       int                              non-zero for the superuser
//-------------------------------------------------------------------------------------------------
static int caller_is_superuser(void)
{
    const Q9X_Process *current = Q9X_g.sched.current;

    return current->os_data == NULL ||
           (Q9X_PbGet32(current->os_data, Q9X_PDA_USER) & Q9X_OWNER_USER_MASK) == 0U;
}

//-------------------------------------------------------------------------------------------------
// Function:     live_process
// Description:  Process with the given ID that is alive (running, active, waiting or suspended),
//               or NULL.
// Parameter:    uint32_t id                      process ID
// Return:       Q9X_Process *                    process or NULL
//-------------------------------------------------------------------------------------------------
static Q9X_Process *live_process(uint32_t id)
{
    Q9X_Process *p = id == 0U || id > Q9X_PID_MAX
        ? NULL : Q9X_ProcLookup(&Q9X_g.procs, (uint16_t)id);

    if (p == NULL || p == Q9X_g.sched.idle)
        return NULL;
    switch (p->state) {
    case Q9X_PROC_RUNNING:
    case Q9X_PROC_ACTIVE:
    case Q9X_PROC_SLEEPING:
    case Q9X_PROC_WAITING:
    case Q9X_PROC_SUSPENDED:
        return p;
    default:
        return NULL;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_aproc
// Description:  Q$Aproc: put a process into the active queue, whatever it waits for
//               (Q9X_TaskActivate). System modules wake a sleeping reader this way (SPF). From user
//               state only the superuser may do it (Q9_ERR_PERMIT), and only for another process or
//               a suspended one (Q9_ERR_IPRCID).
// Parameter:    uint8_t *block                   parameter block (Q9X_APROC_ID)
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_IPRCID or Q9_ERR_PERMIT.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_aproc(uint8_t *block, void *context)
{
    Q9X_Process *target;

    if (from_user_state(context) && !caller_is_superuser())
        return Q9_ERR_PERMIT;
    target = live_process(Q9X_PbGet32(block, Q9X_APROC_ID));
    if (target == NULL)
        return Q9_ERR_IPRCID;
    if (from_user_state(context) && target == Q9X_g.sched.current)
        return Q9_ERR_IPRCID;
    Q9X_TaskActivate(target);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_sspd
// Description:  Q$Sspd: suspend a process until Q$Aproc or a signal activates it. ID 0 or the
//               caller's own ID suspends the caller. Only the superuser may call it from user
//               state (Q9_ERR_PERMIT).
// Parameter:    uint8_t *block                   parameter block (Q9X_PROCID_ID)
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_PERMIT or Q9_ERR_IPRCID.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_sspd(uint8_t *block, void *context)
{
    uint32_t id = Q9X_PbGet32(block, Q9X_PROCID_ID);

    if (from_user_state(context) && !caller_is_superuser())
        return Q9_ERR_PERMIT;
    if (id == 0U)
        return Q9X_TaskSuspend(Q9X_g.sched.current);
    return Q9X_TaskSuspend(live_process(id));
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_nproc
// Description:  Q$Nproc (system state): give the CPU to the next process. The caller should
//               already be in a queue; [PROVISIONAL] a caller that is still running goes back into
//               the active queue like with service 24.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_nproc(uint8_t *block, void *context)
{
    (void)block;
    (void)context;
    Q9X_g.sched.resched = 1U;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_sysdbg
// Description:  Q$Sysdbg: superuser only (Q9_ERR_PERMIT). There is no system-level debugger in this
//               kernel; the call is reported on the console and succeeds.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_sysdbg(uint8_t *block, void *context)
{
    (void)context;
    if (!caller_is_superuser())
        return Q9_ERR_PERMIT;
    Q9X_KPrintf("Q9X: Q$Sysdbg from process %u (%x, %x): no system debugger\n",
                Q9X_g.sched.current->id,
                Q9X_PbGet32(block, Q9X_SYSDBG_PARAM1),
                Q9X_PbGet32(block, Q9X_SYSDBG_PARAM2));
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_clrsigs
// Description:  Q$Clrsigs: drop the pending signals of a process.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_clrsigs(uint8_t *block, void *context)
{
    (void)context;
    return Q9X_TaskClearSignals(Q9X_PbGet32(block, Q9X_PROCID_ID));
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_sigrs
// Description:  Q$Sigrs: change the size of the caller's signal queue.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_sigrs(uint8_t *block, void *context)
{
    (void)context;
    return Q9X_TaskSignalResize(Q9X_PbGet32(block, Q9X_SIGRS_SIGNALS));
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_yield
// Description:  Service 24: the caller gives up the CPU and goes back into the active queue (the
//               system process ignores it).
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_yield(uint8_t *block, void *context)
{
    (void)block;
    (void)context;
    if (Q9X_g.sched.current != Q9X_g.sched.idle)
        Q9X_g.sched.resched = 1U;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_conwrite
// Description:  Q9 debug: write text to the kernel console.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_conwrite(uint8_t *block, void *context)
{
    const char *text = (const char *)Q9X_PbGet32(block, Q9X_CON_TEXT);
    uint32_t length = Q9X_PbGet32(block, Q9X_CON_LENGTH);

    (void)context;
    if (text == NULL)
        return Q9_ERR_BPADDR;
    if (length > CONWRITE_MAX)
        return Q9_ERR_PARAM;
    Q9X_ConsoleWrite(text, length);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_ticks
// Description:  Q9 debug: read the system tick counter.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_ticks(uint8_t *block, void *context)
{
    (void)context;
    Q9X_PbPut32(block, Q9X_TICKS_VALUE, Q9X_g.sched.ticks);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_ssvc
// Description:  Q$Ssvc: a system module registers its own services. Only callers in system state
//               can reach this service.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_ssvc(uint8_t *block, void *context)
{
    (void)context;
    return Q9X_SvcRegister(&Q9X_g.svc, Q9X_PbGet16(block, Q9X_SSVC_FLAGS),
                           (const uint8_t *)Q9X_PbGet32(block, Q9X_SSVC_TABLE),
                           Q9X_PbGet32(block, Q9X_SSVC_COUNT),
                           Q9X_PbGet32(block, Q9X_SSVC_DATA));
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_invoke
// Description:  Run the routine of a dispatch slot. Services of the kernel itself are C functions
//               (marked by KERNEL_SERVICE_TAG in the reserved field); everything else was
//               registered by a system module and is called in the Q9 register convention.
// Parameter:    const Q9X_SvcSlot *slot          dispatch slot
//               uint8_t *block                   caller's parameter block
//               void *context                    register frame of the caller
// Return:       uint32_t                         Error code of the routine.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_invoke(const Q9X_SvcSlot *slot, uint8_t *block,
                           void *context)
{
    uint32_t error;

    if (slot->reserved == KERNEL_SERVICE_TAG)
        error = ((Q9X_SvcHandler)slot->routine)(block, context);
    else
        error = Q9X_NativeService(slot->routine, slot->data, block,
                                  Q9X_g.sched.current->os_desc, context);
#ifdef Q9X_TRACE
#define TRACE_I_OPEN 159        /* Q$Open of the I/O manager: name at +12 */
    /* Diagnostic build: report every failing service with its caller. */
    if (error != Q9_ERR_OK && error != Q9X_SVC_NO_STATUS) {
        uint32_t code = Q9X_PbGet16(block, Q9X_PB_CODE);

        Q9X_KPrintf("Q9X: trace: process %u %s service %u failed: %x",
                    Q9X_g.sched.current->id,
                    from_user_state(context) ? "user" : "system", code, error);
        if (code == Q9_SVC_LINK)
            Q9X_KPrintf(" (name '%s', type %x)",
                        (const char *)Q9X_PbGet32(block, Q9X_LINK_NAME),
                        (uint32_t)Q9X_PbGet16(block, Q9X_LINK_TYLAN));
        if (code == TRACE_I_OPEN && Q9X_PbGet32(block, Q9X_PB_P0) != 0U)
            Q9X_KPrintf(" (path '%s', mode %x)",
                        (const char *)Q9X_PbGet32(block, Q9X_PB_P0),
                        (uint32_t)Q9X_PbGet16(block, Q9X_PB_P1));
        Q9X_KPrintf("\n");
    }
#endif
#ifdef Q9X_TRACE_PROC
    {
        /* Diagnostic build: every call of the process named
         * Q9X_TRACE_PROC with block, result and three parameter words. */
        const char *want = Q9X_TRACE_PROC;
        const char *have = Q9X_g.sched.current->name;

        while (have != NULL && *have != '\0' && *have == *want) {
            ++have;
            ++want;
        }
        if (have != NULL && *have == '\0' && *want == '\0')
            Q9X_KPrintf("Q9X: call %u: %x -> %x [%x %x %x]\n",
                        (uint32_t)Q9X_PbGet16(block, Q9X_PB_CODE),
                        (uint32_t)block, error, Q9X_PbGet32(block, 12U),
                        Q9X_PbGet32(block, 16U), Q9X_PbGet32(block, 20U));
    }
#endif
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_trap
// Description:  INT 0xFF handler: EAX of the caller points to the parameter block, as in the Q9
//               dispatcher (programs also load ECX with it to read the result afterwards; system
//               modules such as RBF set only EAX). The privilege level of the caller's CS selects
//               the dispatch table. Calls from user state are counted in the descriptor (last
//               code, kernel calls below 0x80, I/O calls from 0x80).
// Parameter:    Q9X_TrapFrame *frame             register frame of the caller
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void svc_trap(Q9X_TrapFrame *frame)
{
    uint8_t *block = (uint8_t *)frame->eax;
    uint8_t *desc = Q9X_g.sched.current->os_desc;

    if ((frame->cs & 3U) != 0U && block != NULL && desc != NULL) {
        uint32_t code = Q9X_PbGet16(block, Q9X_PB_CODE);
        uint32_t counter = code < IO_SERVICE_FIRST ? Q9X_OD_F_CALLS : Q9X_OD_I_CALLS;

        Q9X_PbPut32(desc, Q9X_OD_LAST_SVC, code);
        Q9X_PbPut32(desc, counter, Q9X_PbGet32(desc, counter) + 1U);
    }
#ifdef Q9X_TRACE
    if (Q9X_SvcDispatch(&Q9X_g.svc, block, (frame->cs & 3U) == 0U, frame)
            == Q9_ERR_UNKSVC)
        Q9X_KPrintf("Q9X: trace: process %u service %u unknown "
                    "(edition %u, size %u, block %08x, caller %08x)\n",
                    Q9X_g.sched.current->id,
                    (uint32_t)Q9X_PbGet16(block, Q9X_PB_CODE),
                    (uint32_t)Q9X_PbGet16(block, Q9X_PB_EDITION),
                    Q9X_PbGet32(block, Q9X_PB_PARAMSIZE),
                    (uint32_t)block, frame->eip);
#else
    (void)Q9X_SvcDispatch(&Q9X_g.svc, block, (frame->cs & 3U) == 0U, frame);
#endif
    /* A system module that calls with INT 0xFF in the middle of another
     * service (RBF, disk drivers waiting for an event) must leave the CPU
     * here when it blocked, as on the entry through the system globals;
     * the outermost level switches on the way out anyway. */
    if ((frame->cs & 3U) == 0U && Q9X_g.isr_depth > 1U &&
        Q9X_g.irq_depth == 0U && Q9X_g.sched.resched != 0U &&
        Q9X_g.sched.current->state != Q9X_PROC_RUNNING)
        Q9X_CpuReschedule();  /* Q9X_VEC_RESCHED */
}

//-------------------------------------------------------------------------------------------------
// Function:     resched_trap
// Description:  Handler of the reschedule vector: nothing to do, the dispatcher performs the
//               pending process switch on the way out.
// Parameter:    Q9X_TrapFrame *frame             register frame
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void resched_trap(Q9X_TrapFrame *frame)
{
    (void)frame;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SvcCallSystem
// Description:  Run a service from the system table on behalf of the kernel or a system module.
//               The service sees a synthetic register frame that only says "system state". No
//               process switch happens here.
// Parameter:    uint8_t *block                   parameter block
// Return:       uint32_t                         Error code of the service.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_SvcCallSystem(uint8_t *block)
{
    Q9X_TrapFrame frame;
    uint32_t error;

    memset(&frame, 0, sizeof(frame));
    frame.cs = Q9X_SEL_KCODE;
    frame.vector = Q9X_FRAME_SYNTHETIC;
    error = Q9X_SvcDispatch(&Q9X_g.svc, block, 1, &frame);
    return error == Q9X_SVC_NO_STATUS ? Q9_ERR_OK : error;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SvcFromSystem
// Description:  Service call from system state without INT 0xFF (system modules call it through
//               the pointer in the system globals). When the service blocked the caller (sleep,
//               wait, exit), the process leaves the CPU right here through the reschedule vector,
//               even in the middle of another service: its nested context stays on its own stack
//               and the call returns once it runs again. A process that is still runnable is not
//               preempted in system state: only when a system-state process (or the system process
//               at coldstart) leaves the outermost service it entered this way from its own code
//               (no interrupt, Q9X_Process.sys_calls = 1) a pending switch is done at once. Until
//               the call returns, the process counts as being in system state (sys_calls > 0):
//               a kill or a signal waits until it is back in its own code. Inside a hardware
//               interrupt nothing can block.
// Parameter:    uint8_t *block                   caller's parameter block
// Return:       uint32_t                         Error code of the service.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_SvcFromSystem(uint8_t *block)
{
    /* Still the current process at the end: it can only have been away
     * and back. */
    Q9X_Process *current = Q9X_g.sched.current;
    uint32_t error;

    ++current->sys_calls;
    error = Q9X_SvcCallSystem(block);
#ifdef Q9X_TRACE
    if (error == Q9_ERR_UNKSVC)
        Q9X_KPrintf("Q9X: trace: process %u system service %u unknown\n",
                    current->id, (uint32_t)Q9X_PbGet16(block, Q9X_PB_CODE));
#endif
    /* A call nested in another service (a file manager calling the kernel)
     * leaves the CPU only when it blocked. */
    if (Q9X_g.sched.resched != 0U && Q9X_g.irq_depth == 0U &&
        ((Q9X_g.isr_depth == 0U && current->sys_calls == 1U) ||
         current->state != Q9X_PROC_RUNNING)) {
        int blocked = current->state != Q9X_PROC_RUNNING;

        Q9X_CpuReschedule();  /* Q9X_VEC_RESCHED */
        /* Whoever ended the wait may have stored a result (event wait
         * aborted by a signal). */
        if (blocked && error == Q9_ERR_OK)
            error = Q9X_PbGet32(block, Q9X_PB_ERROR);
    }
    --current->sys_calls;
    return error;
}

//-------------------------------------------------------------------------------------------------
// Function:     install_for
// Description:  Install one kernel service for the given caller states.
// Parameter:    uint32_t flags                   Q9X_SVC_USER and/or Q9X_SVC_SYSTEM
//               uint32_t code                    service code
//               Q9X_SvcHandler handler           handler routine
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void install_for(uint32_t flags, uint32_t code, Q9X_SvcHandler handler)
{
    (void)Q9X_SvcSet(&Q9X_g.svc, flags, code, (uint32_t)handler, 0U,
                     KERNEL_SERVICE_TAG, Q9X_SVC_EDITION, Q9X_SVC_EDITION);
}

//-------------------------------------------------------------------------------------------------
// Function:     install
// Description:  Install one kernel service for user-state and system-state callers.
// Parameter:    uint32_t code                    service code
//               Q9X_SvcHandler handler           handler routine
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void install(uint32_t code, Q9X_SvcHandler handler)
{
    install_for(Q9X_SVC_USER | Q9X_SVC_SYSTEM, code, handler);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_SvcInstall
// Description:  Allocate the two dispatch tables, publish them in the system globals, fill in the
//               kernel's own services and hook the system call vector.
// Parameter:    void                             no parameter
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_MEMFUL.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_SvcInstall(void)
{
    Q9X_SvcSlot *user = Q9X_KAlloc(Q9X_SVC_COUNT * sizeof(Q9X_SvcSlot));
    Q9X_SvcSlot *system = Q9X_KAlloc(Q9X_SVC_COUNT * sizeof(Q9X_SvcSlot));

    if (user == NULL || system == NULL)
        return Q9_ERR_MEMFUL;
    Q9X_SvcInit(&Q9X_g.svc, user, system, Q9X_SVC_COUNT, svc_invoke);
    Q9X_OsGlobalsPut32(Q9X_OG_SVC_USER, (uint32_t)user);
    Q9X_OsGlobalsPut32(Q9X_OG_SVC_SYSTEM, (uint32_t)system);
    Q9X_OsGlobalsPut32(Q9X_OG_SYSCALL, (uint32_t)Q9X_SysCallEntry);

    // Services of this file. install() serves both states, install_for() only the given
    // one (system state only, or the debugger calls only for user state).
    install_for(Q9X_SVC_SYSTEM, Q9_SVC_SSVC, svc_ssvc);
    install_for(Q9X_SVC_SYSTEM, Q9_SVC_FINDPD, svc_findpd);
    install_for(Q9X_SVC_SYSTEM, Q9_SVC_ALLPRC, svc_allprc);
    install_for(Q9X_SVC_SYSTEM, Q9_SVC_RETPD, svc_retpd);
    install(Q9_SVC_CHKMEM, svc_chkmem);
    install_for(Q9X_SVC_SYSTEM, Q9_SVC_MOVE, svc_move);
    install_for(Q9X_SVC_SYSTEM, Q9_SVC_IRQ, Q9X_IrqService);
    install(Q9_SVC_EVENT, Q9X_EventService);
    install(Q9_SVC_PRSNAM, svc_prsnam);
    install(Q9_SVC_SLINK, svc_slink);
    install(Q9_SVC_CMPNAM, svc_cmpnam);
    install(Q9_SVC_TIME, svc_time);
    install(Q9_SVC_STIME, svc_stime);
    install(Q9_SVC_YIELD, svc_yield);
    install(Q9_SVC_SPRIOR, svc_sprior);
    install(Q9_SVC_APROC, svc_aproc);
    install(Q9_SVC_WAITPID, svc_waitpid);
    install(Q9_SVC_CHAINM, svc_chainm);
    install(Q9_SVC_MEM, svc_mem);
    install(Q9_SVC_TLINK, svc_tlink);
    install(Q9_SVC_TLINKM, svc_tlinkm);
    install(Q9_SVC_PERMIT, svc_permit);
    install(Q9_SVC_PROTECT, svc_permit);
    install(Q9_SVC_SSPD, svc_sspd);
    install_for(Q9X_SVC_SYSTEM, Q9_SVC_NPROC, svc_nproc);
    install(Q9_SVC_SYSDBG, svc_sysdbg);
    install(Q9_SVC_CLRSIGS, svc_clrsigs);
    install(Q9_SVC_SIGRS, svc_sigrs);
    install(Q9_SVC_LINKM, svc_linkm);
    install(Q9_SVC_SLINKM, svc_slinkm);
    install_for(Q9X_SVC_SYSTEM, Q9_SVC_FMOD, svc_fmod);
    install_for(Q9X_SVC_USER, Q9_SVC_DFORK, svc_dfork);
    install_for(Q9X_SVC_USER, Q9_SVC_DFORKM, svc_dforkm);
    // The other kernel parts install their own services.
    Q9X_DebugInstall();                 /* Q$Dexec, Q$Dexit, Q$Dattach */
    Q9X_TrapSetHandler(Q9X_TRAP_VECTOR, tcall_trap);
    Q9X_LockInstall();
    Q9X_SemaInstall();
    Q9X_InfoInstall();
    Q9X_MdNodeInstall();
    Q9X_LoadInstall();
    Q9X_AlarmInstall();
    install(Q9_SVC_CPYMEM, svc_cpymem);
    install(Q9_SVC_INITDATA, svc_initdata);
    install(Q9_SVC_GETSYS, svc_getsys);
    install(Q9_SVC_SETSYS, svc_setsys);
    Q9X_TrapSetHandler((uint8_t)Q9X_VEC_RESCHED, resched_trap);
    install(Q9_SVC_LINK, svc_link);
    install(Q9_SVC_UNLINK, svc_unlink);
    install(Q9_SVC_UNLOAD, svc_unload);
    install(Q9_SVC_FORK, svc_fork);
    install(Q9_SVC_FORKM, svc_forkm);
    install(Q9_SVC_CHAIN, svc_chain);
    install(Q9_SVC_WAIT, svc_wait);
    install(Q9_SVC_EXIT, svc_exit);
    // Q$ThCreate accepts parameter blocks of edition 1 and 2.
    (void)Q9X_SvcSet(&Q9X_g.svc, Q9X_SVC_USER | Q9X_SVC_SYSTEM, Q9_SVC_THCREATE,
                     (uint32_t)svc_thcreate, 0U, KERNEL_SERVICE_TAG, 1U, 2U);
    install(Q9_SVC_THEXIT, svc_thexit);
    install(Q9_SVC_THCTL, svc_thctl);
    install(Q9_SVC_SEND, svc_send);
    install(Q9_SVC_ICPT, svc_icpt);
    install(Q9_SVC_RTE, svc_rte);
    install(Q9_SVC_SIGMASK, svc_sigmask);
    install(Q9_SVC_SLEEP, svc_sleep);
    install(Q9_SVC_ID, svc_id);
    install(Q9_SVC_SRQMEM, svc_srqmem);
    install(Q9_SVC_SRTMEM, svc_srtmem);
    install(Q9_SVC_Q9_CONWRITE, svc_conwrite);
    install(Q9_SVC_Q9_TICKS, svc_ticks);
    // Hook the service vector last, when the tables are complete.
    Q9X_TrapSetHandler(Q9X_ARCH_SVC_VECTOR, svc_trap);
    Q9X_FilterServices();
    return Q9_ERR_OK;
}
