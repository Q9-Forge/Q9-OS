//-------------------------------------------------------------------------------------------------
// File:         q9ioman.h
//
// Description:  CPU-neutral interface of the Q9 I/O manager: path table, backend registry with
//               prefix routing, path operations and the mapping to Q9 error numbers.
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
// 26-11-27| 0.12| E$Permit                                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9IOMAN_H
#define Q9IOMAN_H

typedef unsigned short Q9IOMAN_u16;
typedef unsigned int Q9IOMAN_u32;

// Result of every manager function.
typedef enum {
    Q9IOMAN_OK = 0,
    Q9IOMAN_E_INVALID_ARGUMENT = 1,
    Q9IOMAN_E_INVALID_PATH = 2,
    Q9IOMAN_E_NO_PATH_SLOTS = 3,
    Q9IOMAN_E_UNSUPPORTED_OPERATION = 4,
    Q9IOMAN_E_NOT_FOUND = 5,
    Q9IOMAN_E_REGISTRY_FULL = 6,
    Q9IOMAN_E_BUSY = 7,
    Q9IOMAN_E_WRONG_MODE = 8,
    Q9IOMAN_E_BAD_MODULE = 9    // module with wrong sync/type or fields outside the module
} Q9IOMAN_Status;

// Q9 error numbers returned to the caller of an I/O service. They are part of the Q9
// interface (existing programs test them) and are the same on every CPU.
#ifndef Q9_ERR_PTHFUL
#define Q9_ERR_PERMIT  0xA4U   // only the owner or the super user may do this
#define Q9_ERR_PTHFUL  0xC8U   // path table full
#define Q9_ERR_BPNUM   0xC9U   // bad path number
#define Q9_ERR_BMODE   0xCBU   // bad I/O mode
#define Q9_ERR_DEVOVF  0xCCU   // device table full
#define Q9_ERR_BMID    0xCDU   // bad module (sync, type or layout)
#define Q9_ERR_MEMFUL  0xCFU   // no memory
#define Q9_ERR_UNKSVC  0xD0U   // unknown service request
#define Q9_ERR_MNF     0xDDU   // module (device) not found
#define Q9_ERR_PARAM   0xE1U   // bad parameter
#define Q9_ERR_DEVBSY  0xFAU   // device busy
#endif

// The larger registry is for LP64 builds. Preserve the small-target ABI.
#if defined(__LP64__)
#define Q9IOMAN_BACKEND_CAPACITY 32
#else
#define Q9IOMAN_BACKEND_CAPACITY 8
#endif
#define Q9IOMAN_ACCESS_READ      0x01   // open mode bit: read
#define Q9IOMAN_ACCESS_WRITE     0x02   // open mode bit: write
#define Q9IOMAN_ACCESS_MASK      0x03

// Operations on an open path (READ .. SET_STATUS) or on a name (MAKE_DIR, DELETE).
typedef enum {
    Q9IOMAN_OP_READ = 0,
    Q9IOMAN_OP_WRITE,
    Q9IOMAN_OP_READ_LINE,
    Q9IOMAN_OP_WRITE_LINE,
    Q9IOMAN_OP_SEEK,
    Q9IOMAN_OP_GET_STATUS,
    Q9IOMAN_OP_SET_STATUS,
    Q9IOMAN_OP_MAKE_DIR,
    Q9IOMAN_OP_DELETE
} Q9IOMAN_Operation;

// Result of an operation: a value and the number of bytes transferred.
typedef struct {
    Q9IOMAN_u32 value;
    Q9IOMAN_u32 transferred;
} Q9IOMAN_Result;

// Backend entry points. The context is the pointer given at registration.
typedef Q9IOMAN_Status (*Q9IOMAN_OpenFn)(void *context, const char *path, Q9IOMAN_u16 mode,
                                         Q9IOMAN_u16 *backend_path);
typedef Q9IOMAN_Status (*Q9IOMAN_OperateFn)(void *context, Q9IOMAN_u16 backend_path,
                                            Q9IOMAN_Operation operation, Q9IOMAN_u32 arg0,
                                            Q9IOMAN_u32 arg1, Q9IOMAN_u32 arg2,
                                            Q9IOMAN_Result *result);
typedef Q9IOMAN_Status (*Q9IOMAN_CloseFn)(void *context, Q9IOMAN_u16 backend_path);
typedef Q9IOMAN_Status (*Q9IOMAN_CreateFn)(void *context, const char *path, Q9IOMAN_u16 mode,
                                           Q9IOMAN_u16 *backend_path);
typedef Q9IOMAN_Status (*Q9IOMAN_NameOperationFn)(void *context, Q9IOMAN_Operation operation,
                                                  const char *path, Q9IOMAN_Result *result);

// Entry table of a backend; open and close are required, the others are optional.
typedef struct Q9IOMAN_BackendOps {
    Q9IOMAN_OpenFn open;
    Q9IOMAN_OperateFn operate;
    Q9IOMAN_CloseFn close;
    Q9IOMAN_CreateFn create;
    Q9IOMAN_NameOperationFn name_operation;
} Q9IOMAN_BackendOps;

// One slot of the path table. The local path number is the slot index plus one.
typedef struct {
    Q9IOMAN_u16 state;
    Q9IOMAN_u16 backend_path;
    Q9IOMAN_u16 access_mode;
    Q9IOMAN_u16 active_operations;
    const Q9IOMAN_BackendOps *backend;
    void *backend_context;
    const char *route_prefix;
} Q9IOMAN_Path;

// A backend registered for a name prefix such as "/dd".
typedef struct {
    const char *prefix;
    const Q9IOMAN_BackendOps *backend;
    void *context;
    Q9IOMAN_u16 state;
} Q9IOMAN_BackendRegistration;

// Manager state. The caller owns this block and the path table; nothing is allocated.
typedef struct {
    Q9IOMAN_Path *paths;
    Q9IOMAN_u16 capacity;
    Q9IOMAN_BackendRegistration backends[Q9IOMAN_BACKEND_CAPACITY];
} Q9IOMAN_Manager;

Q9IOMAN_Status q9ioman_init(Q9IOMAN_Manager *manager, Q9IOMAN_Path *paths, Q9IOMAN_u16 capacity);
Q9IOMAN_Status q9ioman_register_backend(Q9IOMAN_Manager *manager, const char *prefix,
                                        const Q9IOMAN_BackendOps *backend, void *context);
Q9IOMAN_Status q9ioman_unregister_backend(Q9IOMAN_Manager *manager, const char *prefix);
Q9IOMAN_Status q9ioman_open(Q9IOMAN_Manager *manager, const Q9IOMAN_BackendOps *backend,
                            void *backend_context, const char *path, Q9IOMAN_u16 mode,
                            Q9IOMAN_u16 *local_path);
Q9IOMAN_Status q9ioman_open_resolved(Q9IOMAN_Manager *manager, const char *path,
                                     Q9IOMAN_u16 mode, Q9IOMAN_u16 *local_path);
Q9IOMAN_Status q9ioman_create_resolved(Q9IOMAN_Manager *manager, const char *path,
                                       Q9IOMAN_u16 mode, Q9IOMAN_u16 *local_path);
Q9IOMAN_Status q9ioman_name_operation(Q9IOMAN_Manager *manager, const char *path,
                                      Q9IOMAN_Operation operation, Q9IOMAN_Result *result);
Q9IOMAN_Status q9ioman_operate(Q9IOMAN_Manager *manager, Q9IOMAN_u16 local_path,
                               Q9IOMAN_Operation operation, Q9IOMAN_u32 arg0,
                               Q9IOMAN_u32 arg1, Q9IOMAN_u32 arg2, Q9IOMAN_Result *result);
Q9IOMAN_Status q9ioman_close(Q9IOMAN_Manager *manager, Q9IOMAN_u16 local_path);
Q9IOMAN_u16 q9ioman_status_to_error(Q9IOMAN_Status status);

#endif
