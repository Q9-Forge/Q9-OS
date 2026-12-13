//-------------------------------------------------------------------------------------------------
// File:         q9ioman.h
//
// Description:  shared I/O manager: state in the static storage of the module, constants shared with
//               the assembler entry, and the functions of the C part. The module is built with
//               clang as position-independent code without global variables; all mutable state
//               lives in Q9IOX_State, which the assembler entries pass in as a pointer.
// Owner:        cla / afoe
// Version:      0.16
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version                                                          | cla
// 26-11-25| 0.11| Named constants instead of numbers (service records, editions, devtype)  | cla
// 26-11-26| 0.12| Kernel lock for the device (Q$CrLk), path lock prepared like a kernel lock| cla
// 26-11-26| 0.13| Relative names, Q$ChgDir, Q$MakDir, Q$Delete, Q$Attach, Q$Detach; device users| cla
// 26-11-26| 0.14| Service records for two tables (user and system state)                   | afoe
// 26-11-26| 0.15| Alias list                                                               | afoe
// 26-11-26| 0.16| 52 service records (Q$Config)                                            | afoe
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9IOMAN_H
#define Q9IOMAN_H

#define Q9IOX_STATE_SIZE    1024    // static storage of the module (header field data)
#define Q9IOX_MAX_PATHS     64      // system paths; number 0 is not used
#define Q9IOX_MAX_SERVICES  52      // service records registered with Q$SSvc (both tables)
#define Q9IOX_SVC_RECORD    14      // size of one service record (Q9X_SVCREC_SIZE)
#define Q9IOX_EDITION_MIN   1U      // block edition accepted by the I/O services (Q$Dup also
                                    // takes edition 2), and of the blocks the I/O manager builds

#ifndef __ASSEMBLER__
#include <stddef.h>
#include <stdint.h>
#include "q9io_32.h"
#include "q9fman_32.h"

// Everything of the module is hidden: the compiler then addresses it relative to the program
// counter instead of through GOT entries, which would hold absolute (link-time) addresses.
#pragma GCC visibility push(hidden)

// State of the I/O manager in its static storage.
typedef struct {
    uint8_t *globals;                       // system globals
    Q9_DevList *devices;                    // attached devices (list)
    Q9_AliasList *aliases;                  // alias list (system-wide), first element
    Q9_PathCom *paths[Q9IOX_MAX_PATHS];     // system path number -> path descriptor
    uint8_t records[Q9IOX_MAX_SERVICES * Q9IOX_SVC_RECORD];   // service records
} Q9IOX_State;

// ---- assembler part (port entry code) ----
void q9iox_service_entry(void);             // entry of every I/O service (address only)
uint32_t q9iox_kcall(void *block);          // kernel service from system state
uint32_t q9iox_fmcall(void *entry, void *globals, void *block, void *arg);  // file manager entry

// ---- C part ----
uint32_t q9iox_init(Q9IOX_State *st, uint8_t *globals);
uint32_t q9iox_service(Q9IOX_State *st, uint8_t *block, uint8_t *proc, void *frame);

// kernel services (q9ioman.c)
void *q9iox_alloc(uint32_t size);
void q9iox_free(void *memory, uint32_t size);
Q9_ModuleHeader *q9iox_link(const char *name, uint16_t type_lang);
void q9iox_unlink(Q9_ModuleHeader *module);
uint32_t q9iox_initdata(Q9_ModuleHeader *module, void *data);

// alias list (q9ioman_alias.c)
uint32_t q9iox_alias_define(Q9IOX_State *st, const char *alias, const char *real);
void q9iox_alias_read(Q9IOX_State *st, uint8_t *buffer, uint32_t *count);
uint32_t q9iox_alias_resolve(Q9IOX_State *st, const char *name, char **resolved);

// devices (q9ioman_dev.c)
uint32_t q9iox_hold(Q9IOX_State *st, const char *name, uint32_t len, uint16_t mode,
                    uint32_t me, Q9_DevList **dev);
uint32_t q9iox_publish(Q9_ModuleHeader *module);
uint32_t q9iox_attach(Q9IOX_State *st, const char *name, uint32_t len, uint16_t mode,
                      uint32_t me, Q9_DevList **dev);
uint32_t q9iox_detach(Q9IOX_State *st, Q9_DevList *dev);
uint32_t q9iox_fm_call(Q9_DevList *dev, uint32_t index, void *block, void *arg);
void q9iox_lock_init(Q9_Lock *lock);
const char *q9iox_desc_name(Q9_DevList *dev);
uint32_t q9iox_initcall(void *entry, void *globals);
Q9_Lock *q9iox_crlk(void);
void q9iox_dellk(Q9_Lock *lock);

// small helpers (q9ioman.c); the compiler may also call memset and memcpy
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
uint32_t q9iox_strlen(const char *s);
#pragma GCC visibility pop
#endif

#endif
