//-------------------------------------------------------------------------------------------------
// File:         q9io_32.h
//
// Description:  I/O interface for the Q9 32-bit parameter-block ABI: device types, device descriptor
//               part, device table entry, path descriptor header, I/O process descriptor, alias
//               list, interrupt polling entry and the related constants. Shared by kernel, I/O
//               manager, file managers and drivers. Layouts and numbers are part of the Q9
//               interface (existing 32-bit modules depend on them) and must not change; the offset
//               checks at the end of the file guard them.
// Owner:        cla / afoe
// Version:      0.14
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version                                                          | cla
// 26-11-25| 0.11| Owner type and module header from q9module_32.h; descriptor note        | cla
// 26-11-25| 0.12| Sync word of the I/O process descriptor                                  | cla
// 26-11-26| 0.13| Lock owner is a process ID                                               | cla
// 26-12-13| 0.14| Q9_PD_LAST_CLOSE: pipes use it too (they take the image count)          | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9IO_32_H
#define Q9IO_32_H

#include <stdint.h>
#include "q9module_32.h"

// ---- basic types ---------------------------------------------------------------------------

typedef uint32_t Q9_PathId;             // path number
typedef uint32_t Q9_ProcessId;          // process (or thread) ID
typedef uint32_t Q9_Error;              // error number, 0 = none

struct Q9_ProcDesc;                     // process descriptor (kernel)
struct Q9_DevList;
struct Q9_PathCom;

// Queue lock of the kernel, embedded in device table entries and path descriptors.
typedef struct Q9_Lock {
    struct Q9_Lock *id;                 // the lock's own address (its ID)
    Q9_ProcessId owner;                 // ID of the process holding the lock, 0 = free
    struct Q9_ProcDesc *queue_next;     // first process waiting for the lock
    struct Q9_ProcDesc *queue_prev;     // last process waiting for the lock
} Q9_Lock;

// ---- device types (type field of descriptor, device table entry and path) -------------------

#define Q9_DT_SCF     0U    // sequential character devices
#define Q9_DT_RBF     1U    // random block devices (disks)
#define Q9_DT_PIPE    2U    // pipes
#define Q9_DT_SBF     3U    // sequential block devices (tapes)
#define Q9_DT_NFM     4U    // network files
#define Q9_DT_CDFM    5U    // compact disc
#define Q9_DT_UCM     6U    // user communication
#define Q9_DT_SOCK    7U    // sockets
#define Q9_DT_PTTY    8U    // pseudo keyboard
#define Q9_DT_GFM     9U    // graphics
#define Q9_DT_PCF     10U   // PC (FAT) file system
#define Q9_DT_NRF     11U   // non-volatile RAM files
#define Q9_DT_ISDN    12U   // ISDN
#define Q9_DT_MPFM    13U   // MPFM
#define Q9_DT_RTNFM   14U   // real-time network
#define Q9_DT_SPF     15U   // serial protocols
#define Q9_DT_INET    16U   // internet
#define Q9_DT_MFM     17U   // multimedia
#define Q9_DT_DVM     18U   // generic devices
#define Q9_DT_NULL    19U   // null device
#define Q9_DT_DVDFM   20U   // DVD
#define Q9_DT_MODFM   21U   // module directory as a file system
#define Q9_DT_MSGFM   22U   // message queues
                            // codes up to 127 are reserved for the system

// Device class bits (class field); test single bits, other bits may be defined later.
#define Q9_DC_SEQ     0x0001U   // sequential
#define Q9_DC_RND     0x0002U   // random access

// Characters with a meaning in path names.
#define Q9_PATH_DELIM   '/'     // separates the elements of a path
#define Q9_PATH_ENTIRE  '@'     // after a device name: the whole device as one file
#define Q9_PATH_DIR     '.'     // current (".") and parent ("..") directory

// Bits of the state field of a path descriptor.
#define Q9_PD_SYSTATE   0x00000001U     // the request comes from system state
/* Set on open when IOMan can own image counts. The manager still gets
 * the final close under the path lock. SCF sets it; pipeman too, and takes
 * open_count before every request (it needs the number of writers). A
 * manager with per-image state that cannot read open_count leaves it clear. */
#define Q9_PD_LAST_CLOSE 0x00000004U
#define Q9_PD_CALLBACK  0x00000002U     // the I/O manager offers the callback below

// Value of the reserved word of a device table entry after a power-fail signal.
#define Q9_DEV_ACFAIL   0x4143U

// Function codes of the I/O manager callback (Q9_PathCom.callback).
#define Q9_IOCB_LOCK_RSRC    0x01U  // unlock the path, lock a resource, lock the path again
#define Q9_IOCB_UNLOCK_RSRC  0x02U  // unlock a resource
#define Q9_IOCB_LOCK_PATH    0x03U  // lock the path again
#define Q9_IOCB_UNLOCK_PATH  0x04U  // unlock the path
#define Q9_IOCB_FLUSH_LOCK   0x05U  // wait until no process waits for the lock

// Flag in the path count of Q$Ioexit: keep the paths (used by Q$Chain).
#define Q9_IOEXIT_KEEP_PATHS 0x80000000U

#define Q9_NUM_PATHS    32U     // entries of the path table of a process

// Identification code in Q9_IoProc.sync ("IoIo"). Q9_DevList.sync is not used by file
// managers; the I/O manager may leave it at 0.
#define Q9_IOPROC_SYNC  0x496F496FU

// Save area that the I/O manager callback may use.
typedef struct {
    uint32_t data[8];
} Q9_IocbSave;

// ---- device descriptor ------------------------------------------------------------------------

// I/O part of a device descriptor module, at the offset given by the exec field of its module
// header; file manager and driver constants may follow it.
typedef struct {
    void *port;                         // device port address
    uint16_t unit;                      // logical unit number
    uint16_t pd_size;                   // size of a path descriptor for this device
    uint16_t type;                      // device type (Q9_DT_*)
    uint16_t mode;                      // access modes the device supports
    uint32_t fm_name;                   // offset of the file manager name in the module
    uint32_t drv_name;                  // offset of the driver name in the module
    uint16_t dev_class;                 // Q9_DC_* bits
    uint16_t reserved;
} Q9_DevDesc;

// ---- device table -----------------------------------------------------------------------------

// One attached device. The I/O manager keeps them in a doubly linked list.
typedef struct Q9_DevList {
    uint32_t sync;                      // identification code of a valid entry
    struct Q9_DevList *next;            // next entry
    struct Q9_DevList *prev;            // previous entry
    struct Q9_ModuleHeader *fm_module;  // file manager module
    void *fm_static;                    // static storage of the file manager
    struct Q9_ModuleHeader *drv_module; // driver module
    void *drv_static;                   // static storage of the driver
    struct Q9_ModuleHeader *desc_module;// device descriptor module
    void *unit_static;                  // static storage of the logical unit
    void *port;                         // port address
    struct Q9_PathCom *paths;           // open paths on this device (list)
    uint16_t unit;                      // logical unit number
    uint16_t mode;                      // access modes the device supports
    uint16_t pd_size;                   // size of a path descriptor
    uint16_t use_count;                 // number of open paths
    Q9_Lock *lock_id;                   // lock that queues requests for the entry
    Q9_Lock lock;                       // the lock itself
    Q9_ProcessId cur_process;           // process using the device
    uint32_t unit_static_size;          // size of the unit static storage
    uint16_t type;                      // device type (Q9_DT_*)
    uint16_t dev_class;                 // Q9_DC_* bits
    uint16_t intended_users;            // count of intended users (Q$Attach)
    uint16_t reserved;                  // Q9_DEV_ACFAIL after a power fail
    uint32_t fm_globals;                // all static data of the file manager
    uint32_t drv_globals;               // all static data of the driver
    uint32_t reserved2[2];
} Q9_DevList;

// ---- path descriptor --------------------------------------------------------------------------

// Common header of every path descriptor; the file manager's own part follows it.
typedef struct Q9_PathCom {
    Q9_PathId id;                       // path number
    Q9_DevList *dev;                    // device table entry
    Q9_Owner owner;                     // group/user of the process that opened the path
    struct Q9_PathCom *dev_next;        // next open path on the same device
    struct Q9_PathCom *dir_path;        // default directory path
    uint16_t mode;                      // access mode (read/write/update)
    uint16_t open_count;                // number of open images (duplicates)
    uint16_t type;                      // device type (Q9_DT_*)
    uint16_t dev_class;                 // Q9_DC_* bits
    Q9_ProcessId cur_process;           // process using the path
    uint8_t *name_part;                 // rest of the path name still to be parsed
    uint8_t *name;                      // complete path name
    uint32_t name_size;                 // size of the path name buffer
    Q9_Lock lock;                       // lock of the path
    void *async;                        // resource for asynchronous I/O
    uint32_t state;                     // Q9_PD_* bits
    Q9_Error (*callback)(struct Q9_PathCom *path, Q9_IocbSave *save, uint32_t code, ...);
                                        // I/O manager callback (with Q9_PD_CALLBACK)
    void *callback_data;                // reserved for the callback
    uint32_t reserved[5];
} Q9_PathCom;

// ---- alias list -------------------------------------------------------------------------------

// Element of the alias list; source and target strings follow the element.
typedef struct Q9_AliasList {
    uint32_t size;                      // size of the element with its strings
    struct Q9_AliasList *prev;
    struct Q9_AliasList *next;
    uint16_t source_count;              // number of elements in the source string
    uint16_t source_size;               // size of the source (alias) string
    uint16_t target_size;               // size of the target string
} Q9_AliasList;

// ---- I/O process descriptor -------------------------------------------------------------------

// I/O state of a process, kept by the I/O manager.
typedef struct Q9_IoProc {
    uint32_t sync;                      // identification code of a valid descriptor
    Q9_ProcessId id;                    // process ID
    struct Q9_IoProc *queue_prev;       // previous process in the I/O queue
    struct Q9_IoProc *queue_next;       // next process in the I/O queue
    Q9_ProcessId deadlock_next;         // next process in a deadlock chain
    uint32_t sched;                     // scheduling priority
    Q9_Owner owner;                     // owner of the process
    uint16_t priority;                  // process priority
    uint16_t ext_paths;                 // entries of the extended path table
    uint32_t bytes_read;                // bytes read by the process
    uint32_t bytes_written;             // bytes written by the process
    Q9_PathId paths[Q9_NUM_PATHS];      // local path number -> system path number
    Q9_PathId exec_dir;                 // default execution directory path
    Q9_PathId data_dir;                 // default data directory path
    Q9_AliasList *alias_cur;            // current alias element while reading the list
    struct Q9_ProcDesc *path_threads[Q9_NUM_PATHS];  // thread representing each path
    struct Q9_ProcDesc *exec_dir_thread;// thread of the execution directory path
    struct Q9_ProcDesc *data_dir_thread;// thread of the data directory path
    Q9_PathId *ext_path_table;          // extended path table
    uint32_t reserved[3];
} Q9_IoProc;

// ---- interrupt polling table ------------------------------------------------------------------

// Entry of the interrupt polling table (vectored and autovectored interrupts). The order of
// the fields is fixed: the interrupt dispatch relies on it.
typedef struct Q9_PollEntry {
    struct Q9_PollEntry *next;          // next entry
    void *service;                      // service routine
    void *poll;                         // polling address
    uint8_t *statics;                   // static storage of the routine
    uint8_t priority;                   // lower numbers are polled first
    uint8_t reserved;
} Q9_PollEntry;

// ---- layout checks (the 32-bit parameter-block ABI) ---------------------------------------------------------------

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L && UINTPTR_MAX == UINT32_MAX
#include <stddef.h>
#define Q9IO_AT(t, f, o) _Static_assert(offsetof(t, f) == (o), #t "." #f " at " #o)
Q9IO_AT(Q9_Lock, owner, 0x04); Q9IO_AT(Q9_Lock, queue_prev, 0x0C);
_Static_assert(sizeof(Q9_Lock) == 0x10, "Q9_Lock size");
Q9IO_AT(Q9_DevDesc, unit, 0x04); Q9IO_AT(Q9_DevDesc, fm_name, 0x0C);
Q9IO_AT(Q9_DevDesc, drv_name, 0x10); Q9IO_AT(Q9_DevDesc, dev_class, 0x14);
_Static_assert(sizeof(Q9_DevDesc) == 0x18, "Q9_DevDesc size");
Q9IO_AT(Q9_DevList, next, 0x04); Q9IO_AT(Q9_DevList, fm_module, 0x0C);
Q9IO_AT(Q9_DevList, drv_static, 0x18); Q9IO_AT(Q9_DevList, port, 0x24);
Q9IO_AT(Q9_DevList, paths, 0x28); Q9IO_AT(Q9_DevList, unit, 0x2C);
Q9IO_AT(Q9_DevList, use_count, 0x32); Q9IO_AT(Q9_DevList, lock_id, 0x34);
Q9IO_AT(Q9_DevList, lock, 0x38); Q9IO_AT(Q9_DevList, cur_process, 0x48);
Q9IO_AT(Q9_DevList, unit_static_size, 0x4C); Q9IO_AT(Q9_DevList, type, 0x50);
Q9IO_AT(Q9_DevList, reserved, 0x56); Q9IO_AT(Q9_DevList, fm_globals, 0x58);
Q9IO_AT(Q9_DevList, reserved2, 0x60);
_Static_assert(sizeof(Q9_DevList) == 0x68, "Q9_DevList size");
Q9IO_AT(Q9_PathCom, dev, 0x04); Q9IO_AT(Q9_PathCom, owner, 0x08);
Q9IO_AT(Q9_PathCom, dir_path, 0x10); Q9IO_AT(Q9_PathCom, mode, 0x14);
Q9IO_AT(Q9_PathCom, dev_class, 0x1A); Q9IO_AT(Q9_PathCom, cur_process, 0x1C);
Q9IO_AT(Q9_PathCom, name, 0x24); Q9IO_AT(Q9_PathCom, name_size, 0x28);
Q9IO_AT(Q9_PathCom, lock, 0x2C); Q9IO_AT(Q9_PathCom, async, 0x3C);
Q9IO_AT(Q9_PathCom, state, 0x40); Q9IO_AT(Q9_PathCom, callback, 0x44);
Q9IO_AT(Q9_PathCom, callback_data, 0x48); Q9IO_AT(Q9_PathCom, reserved, 0x4C);
_Static_assert(sizeof(Q9_PathCom) == 0x60, "Q9_PathCom size");
Q9IO_AT(Q9_AliasList, source_count, 0x0C); Q9IO_AT(Q9_AliasList, target_size, 0x10);
Q9IO_AT(Q9_IoProc, id, 0x04); Q9IO_AT(Q9_IoProc, deadlock_next, 0x10);
Q9IO_AT(Q9_IoProc, owner, 0x18); Q9IO_AT(Q9_IoProc, ext_paths, 0x1E);
Q9IO_AT(Q9_IoProc, bytes_written, 0x24); Q9IO_AT(Q9_IoProc, paths, 0x28);
Q9IO_AT(Q9_IoProc, exec_dir, 0xA8); Q9IO_AT(Q9_IoProc, data_dir, 0xAC);
Q9IO_AT(Q9_IoProc, alias_cur, 0xB0); Q9IO_AT(Q9_IoProc, path_threads, 0xB4);
Q9IO_AT(Q9_IoProc, exec_dir_thread, 0x134); Q9IO_AT(Q9_IoProc, data_dir_thread, 0x138);
Q9IO_AT(Q9_IoProc, ext_path_table, 0x13C); Q9IO_AT(Q9_IoProc, reserved, 0x140);
_Static_assert(sizeof(Q9_IoProc) == 0x14C, "Q9_IoProc size");
Q9IO_AT(Q9_PollEntry, statics, 0x0C); Q9IO_AT(Q9_PollEntry, priority, 0x10);
#undef Q9IO_AT
#endif

#endif
