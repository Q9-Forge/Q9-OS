//-------------------------------------------------------------------------------------------------
// File:         q9ioman.c
//
// Description:  CPU-neutral core of the Q9 I/O manager. Keeps the path table, routes names to
//               registered backends by their longest matching prefix and forwards path
//               operations. Backends may call back into the manager (re-entrant): a slot is
//               reserved before a backend is called and an active path cannot be closed.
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
// 26-11-24| 0.11| Status and error numbers for the 68k device layer                        | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9ioman.h"

#define Q9IOMAN_PATH_FREE     0
#define Q9IOMAN_PATH_OPEN     1
#define Q9IOMAN_PATH_OPENING  2
#define Q9IOMAN_PATH_CLOSING  3
#define Q9IOMAN_BACKEND_FREE  0
#define Q9IOMAN_BACKEND_USED  1

static Q9IOMAN_Status q9ioman_open_backend(Q9IOMAN_Manager *manager,
                                           const Q9IOMAN_BackendOps *backend,
                                           void *backend_context, const char *path,
                                           const char *route_prefix, Q9IOMAN_u16 mode,
                                           int create, Q9IOMAN_u16 *local_path);
static Q9IOMAN_u16 q9ioman_prefix_length(const char *text);

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_find_backend
// Description:  Finds the backend whose prefix is the longest one matching the start of the
//               name. A prefix matches only at a name boundary ("/dd" matches "/dd/x" and the
//               raw device name "/dd@", but not "/ddx").
// Parameter:    Q9IOMAN_Manager *manager         manager state
//               const char *path                 name to route
// Return:       Q9IOMAN_BackendRegistration *    selected registration, or 0 if none matches
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_BackendRegistration *q9ioman_find_backend(Q9IOMAN_Manager *manager,
                                                         const char *path)
{
    Q9IOMAN_BackendRegistration *backends;
    Q9IOMAN_BackendRegistration *entry;
    Q9IOMAN_BackendRegistration *selected = 0;
    Q9IOMAN_u16 index;
    Q9IOMAN_u16 selected_length = 0;
    Q9IOMAN_u16 path_length;

    if (manager == 0 || manager->paths == 0 || path == 0)
        return 0;
    path_length = q9ioman_prefix_length(path);
    backends = manager->backends;
    for (index = 0; index < Q9IOMAN_BACKEND_CAPACITY; ++index) {
        entry = &backends[index];
        if (entry->state == Q9IOMAN_BACKEND_USED) {
            Q9IOMAN_u16 length = q9ioman_prefix_length(entry->prefix);
            Q9IOMAN_u16 pos;
            for (pos = 0; pos < length && pos < path_length &&
                 entry->prefix[pos] == path[pos]; ++pos) { }
            if (pos == length && length <= path_length &&
                (path[length] == '\0' || path[length] == '/' ||
                 (path[length] == '@' && path[length + 1] == '\0')) &&
                length > selected_length) {
                selected = entry;
                selected_length = length;
            }
        }
    }
    return selected;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_find_path
// Description:  Returns the slot of an open local path number.
// Parameter:    Q9IOMAN_Manager *manager         manager state
//               Q9IOMAN_u16 local_path           local path number (1 .. capacity)
// Return:       Q9IOMAN_Path *                   slot, or 0 if the number is not an open path
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Path *q9ioman_find_path(Q9IOMAN_Manager *manager, Q9IOMAN_u16 local_path)
{
    Q9IOMAN_u16 index;
    Q9IOMAN_Path *paths;
    Q9IOMAN_Path *path;

    if (manager == 0 || manager->paths == 0 || local_path == 0)
        return 0;
    if (local_path > manager->capacity)
        return 0;

    // Index the array instead of adding to the pointer: the 68k QCC backend scales
    // pointer + 1 wrongly, array indexing uses the structure size.
    index = (Q9IOMAN_u16)(local_path - 1);
    paths = manager->paths;
    path = &paths[index];
    if (path->state != Q9IOMAN_PATH_OPEN)
        return 0;
    return path;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_init
// Description:  Initializes a manager with a caller-owned path table and clears the backend
//               registry.
// Parameter:    Q9IOMAN_Manager *manager         manager state to initialize
//               Q9IOMAN_Path *paths              path table (capacity entries)
//               Q9IOMAN_u16 capacity             number of path slots, at least 1
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or Q9IOMAN_E_INVALID_ARGUMENT
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_init(Q9IOMAN_Manager *manager, Q9IOMAN_Path *paths, Q9IOMAN_u16 capacity)
{
    Q9IOMAN_u16 index;
    Q9IOMAN_Path *path;
    Q9IOMAN_BackendRegistration *backends;
    Q9IOMAN_BackendRegistration *entry;

    if (manager == 0 || paths == 0 || capacity == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;

    manager->paths = paths;
    manager->capacity = capacity;
    for (index = 0; index < capacity; ++index) {
        path = &paths[index];
        path->state = Q9IOMAN_PATH_FREE;
        path->backend_path = 0;
        path->access_mode = 0;
        path->active_operations = 0;
        path->backend = 0;
        path->backend_context = 0;
        path->route_prefix = 0;
    }
    backends = manager->backends;
    for (index = 0; index < Q9IOMAN_BACKEND_CAPACITY; ++index) {
        entry = &backends[index];
        entry->prefix = 0;
        entry->backend = 0;
        entry->context = 0;
        entry->state = Q9IOMAN_BACKEND_FREE;
    }
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_prefix_length
// Description:  Length of a NUL-terminated string, limited to 65535.
// Parameter:    const char *text                 string, may be 0
// Return:       Q9IOMAN_u16                      length in bytes (0 for a null pointer)
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_u16 q9ioman_prefix_length(const char *text)
{
    Q9IOMAN_u16 length = 0;

    if (text == 0)
        return 0;
    while (text[length] != '\0' && length != 65535U)
        ++length;
    return length;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_text_equal
// Description:  Compares two NUL-terminated strings.
// Parameter:    const char *left                 first string, may be 0
//               const char *right                second string, may be 0
// Return:       int                              1 if both are equal and not null, else 0
//-------------------------------------------------------------------------------------------------
static int q9ioman_text_equal(const char *left, const char *right)
{
    Q9IOMAN_u16 index = 0;

    if (left == 0 || right == 0)
        return 0;
    while (left[index] != '\0' && right[index] != '\0') {
        if (left[index] != right[index])
            return 0;
        ++index;
    }
    return left[index] == right[index];
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_register_backend
// Description:  Registers a backend for a name prefix. The prefix string and the entry table
//               stay owned by the caller and must remain valid while registered.
// Parameter:    Q9IOMAN_Manager *manager         manager state
//               const char *prefix               name prefix, e.g. "/dd"
//               const Q9IOMAN_BackendOps *backend entry table (open and close required)
//               void *context                    passed to every backend call
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_INVALID_ARGUMENT (also
//                                                for a duplicate prefix) or
//                                                Q9IOMAN_E_REGISTRY_FULL
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_register_backend(Q9IOMAN_Manager *manager, const char *prefix,
                                        const Q9IOMAN_BackendOps *backend, void *context)
{
    Q9IOMAN_BackendRegistration *backends;
    Q9IOMAN_BackendRegistration *entry;
    Q9IOMAN_BackendRegistration *free_entry = 0;
    Q9IOMAN_u16 index;
    Q9IOMAN_u16 prefix_length = q9ioman_prefix_length(prefix);

    if (manager == 0 || manager->paths == 0 || prefix_length == 0 ||
        backend == 0 || backend->open == 0 || backend->close == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    backends = manager->backends;
    for (index = 0; index < Q9IOMAN_BACKEND_CAPACITY; ++index) {
        entry = &backends[index];
        if (entry->state == Q9IOMAN_BACKEND_USED) {
            Q9IOMAN_u16 other_length = q9ioman_prefix_length(entry->prefix);
            Q9IOMAN_u16 pos;
            if (other_length == prefix_length) {
                for (pos = 0; pos < prefix_length &&
                     entry->prefix[pos] == prefix[pos]; ++pos) { }
                if (pos == prefix_length)
                    return Q9IOMAN_E_INVALID_ARGUMENT;
            }
        } else if (free_entry == 0) {
            free_entry = entry;
        }
    }
    if (free_entry == 0)
        return Q9IOMAN_E_REGISTRY_FULL;
    free_entry->prefix = prefix;
    free_entry->backend = backend;
    free_entry->context = context;
    free_entry->state = Q9IOMAN_BACKEND_USED;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_unregister_backend
// Description:  Removes the registration of a prefix. Refused while a path opened through
//               this prefix is still in use.
// Parameter:    Q9IOMAN_Manager *manager         manager state
//               const char *prefix               prefix given at registration
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_NOT_FOUND,
//                                                Q9IOMAN_E_BUSY or Q9IOMAN_E_INVALID_ARGUMENT
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_unregister_backend(Q9IOMAN_Manager *manager, const char *prefix)
{
    Q9IOMAN_BackendRegistration *backends;
    Q9IOMAN_BackendRegistration *entry = 0;
    Q9IOMAN_u16 entry_index;
    Q9IOMAN_u16 prefix_length = q9ioman_prefix_length(prefix);
    Q9IOMAN_Path *paths;
    Q9IOMAN_Path *path;
    Q9IOMAN_u16 path_index;

    if (manager == 0 || manager->paths == 0 || prefix_length == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    backends = manager->backends;
    for (entry_index = 0; entry_index < Q9IOMAN_BACKEND_CAPACITY; ++entry_index) {
        Q9IOMAN_u16 pos;
        entry = &backends[entry_index];
        if (entry->state != Q9IOMAN_BACKEND_USED)
            continue;
        if (q9ioman_prefix_length(entry->prefix) != prefix_length)
            continue;
        for (pos = 0; pos < prefix_length && entry->prefix[pos] == prefix[pos]; ++pos) { }
        if (pos == prefix_length)
            break;
    }
    if (entry_index == Q9IOMAN_BACKEND_CAPACITY)
        return Q9IOMAN_E_NOT_FOUND;

    paths = manager->paths;
    for (path_index = 0; path_index < manager->capacity; ++path_index) {
        path = &paths[path_index];
        if (path->state != Q9IOMAN_PATH_FREE &&
            q9ioman_text_equal(path->route_prefix, entry->prefix))
            return Q9IOMAN_E_BUSY;
    }
    entry->prefix = 0;
    entry->backend = 0;
    entry->context = 0;
    entry->state = Q9IOMAN_BACKEND_FREE;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_open_resolved
// Description:  Opens a name through the backend registered for its prefix.
// Parameter:    Q9IOMAN_Manager *manager         manager state
//               const char *path                 name to open
//               Q9IOMAN_u16 mode                 access mode (0 = read and write)
//               Q9IOMAN_u16 *local_path          receives the local path number (0 on error)
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_NOT_FOUND or the error
//                                                of the backend
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_open_resolved(Q9IOMAN_Manager *manager, const char *path,
                                     Q9IOMAN_u16 mode, Q9IOMAN_u16 *local_path)
{
    Q9IOMAN_BackendRegistration *selected;

    if (local_path == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    *local_path = 0;
    if (manager == 0 || path == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    selected = q9ioman_find_backend(manager, path);
    if (selected == 0)
        return Q9IOMAN_E_NOT_FOUND;
    return q9ioman_open_backend(manager, selected->backend, selected->context, path,
                                selected->prefix, mode, 0, local_path);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_create_resolved
// Description:  Creates a name through the backend registered for its prefix and opens it.
// Parameter:    Q9IOMAN_Manager *manager         manager state
//               const char *path                 name to create
//               Q9IOMAN_u16 mode                 access mode (0 = read and write)
//               Q9IOMAN_u16 *local_path          receives the local path number (0 on error)
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_NOT_FOUND,
//                                                Q9IOMAN_E_UNSUPPORTED_OPERATION or the error
//                                                of the backend
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_create_resolved(Q9IOMAN_Manager *manager, const char *path,
                                       Q9IOMAN_u16 mode, Q9IOMAN_u16 *local_path)
{
    Q9IOMAN_BackendRegistration *selected;

    if (local_path == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    *local_path = 0;
    if (manager == 0 || path == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    selected = q9ioman_find_backend(manager, path);
    if (selected == 0)
        return Q9IOMAN_E_NOT_FOUND;
    if (selected->backend == 0 || selected->backend->create == 0)
        return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    return q9ioman_open_backend(manager, selected->backend, selected->context, path,
                                selected->prefix, mode, 1, local_path);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_name_operation
// Description:  Runs an operation on a name (make directory, delete) in the backend registered
//               for its prefix. No path is opened.
// Parameter:    Q9IOMAN_Manager *manager         manager state
//               const char *path                 name
//               Q9IOMAN_Operation operation      Q9IOMAN_OP_MAKE_DIR or Q9IOMAN_OP_DELETE
//               Q9IOMAN_Result *result           receives the result of the backend
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_NOT_FOUND,
//                                                Q9IOMAN_E_UNSUPPORTED_OPERATION or the error
//                                                of the backend
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_name_operation(Q9IOMAN_Manager *manager, const char *path,
                                      Q9IOMAN_Operation operation, Q9IOMAN_Result *result)
{
    Q9IOMAN_BackendRegistration *selected;

    if (manager == 0 || path == 0 || result == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    if (operation != Q9IOMAN_OP_MAKE_DIR && operation != Q9IOMAN_OP_DELETE)
        return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    result->value = 0;
    result->transferred = 0;
    selected = q9ioman_find_backend(manager, path);
    if (selected == 0)
        return Q9IOMAN_E_NOT_FOUND;
    if (selected->backend == 0 || selected->backend->name_operation == 0)
        return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    return selected->backend->name_operation(selected->context, operation, path, result);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_open_backend
// Description:  Takes a free slot, marks it as opening and calls open or create of the
//               backend. The slot is reserved before the call because the backend may call
//               back into the manager; on failure it is released again.
// Parameter:    Q9IOMAN_Manager *manager         manager state
//               const Q9IOMAN_BackendOps *backend entry table of the backend
//               void *backend_context            context of the backend
//               const char *path                 name to open or create
//               const char *route_prefix         prefix the name was routed by, or 0
//               Q9IOMAN_u16 mode                 access mode (0 = read and write)
//               int create                       1 = create, 0 = open
//               Q9IOMAN_u16 *local_path          receives the local path number (0 on error)
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_NO_PATH_SLOTS,
//                                                Q9IOMAN_E_INVALID_ARGUMENT or the error of
//                                                the backend
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Status q9ioman_open_backend(Q9IOMAN_Manager *manager,
                                           const Q9IOMAN_BackendOps *backend,
                                           void *backend_context, const char *path,
                                           const char *route_prefix, Q9IOMAN_u16 mode,
                                           int create, Q9IOMAN_u16 *local_path)
{
    Q9IOMAN_u16 index;
    Q9IOMAN_u16 backend_path;
    Q9IOMAN_Status status;
    Q9IOMAN_Path *paths;
    Q9IOMAN_Path *path_slot;

    if (local_path == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    *local_path = 0;
    if (manager == 0 || manager->paths == 0 || backend == 0 ||
        (create ? backend->create == 0 : backend->open == 0) ||
        backend->close == 0 || path == 0 || manager->capacity == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;

    paths = manager->paths;
    for (index = 0; index < manager->capacity; ++index) {
        path_slot = &paths[index];
        if (path_slot->state == Q9IOMAN_PATH_FREE)
            break;
    }
    if (index == manager->capacity)
        return Q9IOMAN_E_NO_PATH_SLOTS;

    path_slot->state = Q9IOMAN_PATH_OPENING;
    path_slot->backend = backend;
    path_slot->backend_context = backend_context;
    path_slot->route_prefix = route_prefix;
    path_slot->active_operations = 0;
    path_slot->access_mode = (Q9IOMAN_u16)(mode & Q9IOMAN_ACCESS_MASK);
    if (mode == 0)
        path_slot->access_mode = Q9IOMAN_ACCESS_READ | Q9IOMAN_ACCESS_WRITE;

    backend_path = 0;
    if (create)
        status = backend->create(backend_context, path, mode, &backend_path);
    else
        status = backend->open(backend_context, path, mode, &backend_path);
    if (status != Q9IOMAN_OK) {
        path_slot->backend_path = 0;
        path_slot->access_mode = 0;
        path_slot->active_operations = 0;
        path_slot->backend = 0;
        path_slot->backend_context = 0;
        path_slot->route_prefix = 0;
        path_slot->state = Q9IOMAN_PATH_FREE;
        return status;
    }

    path_slot->backend_path = backend_path;
    path_slot->state = Q9IOMAN_PATH_OPEN;
    *local_path = (Q9IOMAN_u16)(index + 1);
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_open
// Description:  Opens a name through an explicitly given backend, without prefix routing.
// Parameter:    Q9IOMAN_Manager *manager         manager state
//               const Q9IOMAN_BackendOps *backend entry table of the backend
//               void *backend_context            context of the backend
//               const char *path                 name to open
//               Q9IOMAN_u16 mode                 access mode (0 = read and write)
//               Q9IOMAN_u16 *local_path          receives the local path number (0 on error)
// Return:       Q9IOMAN_Status                   see q9ioman_open_backend
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_open(Q9IOMAN_Manager *manager, const Q9IOMAN_BackendOps *backend,
                            void *backend_context, const char *path, Q9IOMAN_u16 mode,
                            Q9IOMAN_u16 *local_path)
{
    return q9ioman_open_backend(manager, backend, backend_context, path, 0, mode, 0, local_path);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_operate
// Description:  Forwards an operation on an open path to its backend. Read and write are
//               checked against the access mode first; while the backend runs, the path
//               counts as active and cannot be closed.
// Parameter:    Q9IOMAN_Manager *manager         manager state
//               Q9IOMAN_u16 local_path           local path number
//               Q9IOMAN_Operation operation      Q9IOMAN_OP_READ .. Q9IOMAN_OP_SET_STATUS
//               Q9IOMAN_u32 arg0                 first argument (buffer, position, status code)
//               Q9IOMAN_u32 arg1                 second argument (status buffer)
//               Q9IOMAN_u32 arg2                 third argument (byte count)
//               Q9IOMAN_Result *result           receives the result of the backend
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_INVALID_PATH,
//                                                Q9IOMAN_E_WRONG_MODE, Q9IOMAN_E_BUSY,
//                                                Q9IOMAN_E_UNSUPPORTED_OPERATION or the error
//                                                of the backend
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_operate(Q9IOMAN_Manager *manager, Q9IOMAN_u16 local_path,
                               Q9IOMAN_Operation operation, Q9IOMAN_u32 arg0,
                               Q9IOMAN_u32 arg1, Q9IOMAN_u32 arg2, Q9IOMAN_Result *result)
{
    Q9IOMAN_Path *path;
    Q9IOMAN_Status status;

    if (result == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    result->value = 0;
    result->transferred = 0;
    if (operation < Q9IOMAN_OP_READ || operation > Q9IOMAN_OP_SET_STATUS)
        return Q9IOMAN_E_UNSUPPORTED_OPERATION;

    path = q9ioman_find_path(manager, local_path);
    if (path == 0)
        return Q9IOMAN_E_INVALID_PATH;
    if (path->backend == 0 || path->backend->operate == 0)
        return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    if ((operation == Q9IOMAN_OP_READ || operation == Q9IOMAN_OP_READ_LINE) &&
        (path->access_mode & Q9IOMAN_ACCESS_READ) == 0)
        return Q9IOMAN_E_WRONG_MODE;
    if ((operation == Q9IOMAN_OP_WRITE || operation == Q9IOMAN_OP_WRITE_LINE) &&
        (path->access_mode & Q9IOMAN_ACCESS_WRITE) == 0)
        return Q9IOMAN_E_WRONG_MODE;

    if (path->active_operations == 65535U)
        return Q9IOMAN_E_BUSY;
    ++path->active_operations;
    status = path->backend->operate(path->backend_context, path->backend_path, operation,
                                    arg0, arg1, arg2, result);
    --path->active_operations;
    return status;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_close
// Description:  Closes an open path through its backend and releases the slot. If the backend
//               refuses, the path stays open.
// Parameter:    Q9IOMAN_Manager *manager         manager state
//               Q9IOMAN_u16 local_path           local path number
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_INVALID_PATH,
//                                                Q9IOMAN_E_BUSY,
//                                                Q9IOMAN_E_UNSUPPORTED_OPERATION or the error
//                                                of the backend
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_close(Q9IOMAN_Manager *manager, Q9IOMAN_u16 local_path)
{
    Q9IOMAN_Path *path = q9ioman_find_path(manager, local_path);
    Q9IOMAN_Status status;

    if (path == 0)
        return Q9IOMAN_E_INVALID_PATH;
    if (path->backend == 0 || path->backend->close == 0)
        return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    if (path->active_operations != 0)
        return Q9IOMAN_E_BUSY;

    // CLOSING makes the slot invisible to q9ioman_find_path, so a backend that calls
    // back into the manager cannot close the same path a second time.
    path->state = Q9IOMAN_PATH_CLOSING;
    status = path->backend->close(path->backend_context, path->backend_path);
    if (status != Q9IOMAN_OK) {
        path->state = Q9IOMAN_PATH_OPEN;
        return status;
    }

    path->state = Q9IOMAN_PATH_FREE;
    path->backend_path = 0;
    path->access_mode = 0;
    path->active_operations = 0;
    path->backend = 0;
    path->backend_context = 0;
    path->route_prefix = 0;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_status_to_error
// Description:  Maps a manager status to the Q9 error number returned to the caller.
// Parameter:    Q9IOMAN_Status status            manager status
// Return:       Q9IOMAN_u16                      0 for Q9IOMAN_OK, else a Q9_ERR_* number
//-------------------------------------------------------------------------------------------------
Q9IOMAN_u16 q9ioman_status_to_error(Q9IOMAN_Status status)
{
    switch (status) {
    case Q9IOMAN_OK:
        return 0;
    case Q9IOMAN_E_INVALID_ARGUMENT:
        return Q9_ERR_PARAM;
    case Q9IOMAN_E_INVALID_PATH:
        return Q9_ERR_BPNUM;
    case Q9IOMAN_E_WRONG_MODE:
        return Q9_ERR_BMODE;
    case Q9IOMAN_E_NO_PATH_SLOTS:
    case Q9IOMAN_E_REGISTRY_FULL:
        return Q9_ERR_PTHFUL;
    case Q9IOMAN_E_NOT_FOUND:
        return Q9_ERR_MNF;
    case Q9IOMAN_E_BAD_MODULE:
        return Q9_ERR_BMID;
    case Q9IOMAN_E_UNSUPPORTED_OPERATION:
    default:
        return Q9_ERR_UNKSVC;
    }
}
