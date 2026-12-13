//-------------------------------------------------------------------------------------------------
// File:         q9k_syscall.h
//
// Description:  System call dispatch tables and parameter block access (portable part,
//               host-testable).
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
// 26-11-25| 0.11| Service record fields by name (Q9X_SVCREC_*)                             | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_SYSCALL_H
#define Q9X86_SYSCALL_H

#include <stdint.h>

#include "../core/q9k_svcnum.h"

/*
 * Kernel service handler (C calling convention).
 *   block   - caller's parameter block
 *   context - opaque value passed through from the dispatcher
 * Returns the error code that is stored into the block.
 */
typedef uint32_t (*Q9X_SvcHandler)(uint8_t *block, void *context);

/* Handler result: do not write an error code into the parameter block. */
#define Q9X_SVC_NO_STATUS 0xFFFFFFFFU

/* Table selection flags (same values as Q$Ssvc uses). */
#define Q9X_SVC_USER   1U           /* callers in user state */
#define Q9X_SVC_SYSTEM 2U           /* callers in system state */

/* Size of one service record handed to Q$Ssvc. */
#define Q9X_SVC_RECORD_SIZE Q9X_SVCREC_SIZE

/*
 * One dispatch slot, 16 bytes, in the Q9 layout.
 * routine == 0 means "unknown service". The meaning of routine/data is
 * up to the invoke callback of the table.
 */
typedef struct {
    uint32_t routine;               /* service routine */
    uint32_t data;                  /* data pointer handed to the routine */
    uint32_t reserved;              /* copied from the service record */
    uint16_t edition_min;           /* lowest accepted block edition */
    uint16_t edition_max;           /* highest accepted block edition */
} Q9X_SvcSlot;

/* Callback that runs the routine of a slot. */
typedef uint32_t (*Q9X_SvcInvoke)(const Q9X_SvcSlot *slot, uint8_t *block,
                                  void *context);

/* The two dispatch tables, indexed by function code. */
typedef struct {
    Q9X_SvcSlot *user;              /* callers in user state */
    Q9X_SvcSlot *system;            /* callers in system state */
    uint32_t count;                 /* number of slots per table */
    Q9X_SvcInvoke invoke;
} Q9X_SvcTable;

/* Bind the tables to their storage; every function code is unknown. */
void Q9X_SvcInit(Q9X_SvcTable *table, Q9X_SvcSlot *user, Q9X_SvcSlot *system,
                 uint32_t count, Q9X_SvcInvoke invoke);

/* Install one service in the selected table(s). */
uint32_t Q9X_SvcSet(Q9X_SvcTable *table, uint32_t flags, uint32_t code,
                    uint32_t routine, uint32_t data, uint32_t reserved,
                    uint16_t edition_min, uint16_t edition_max);

/* Install an array of 14-byte service records (core of Q$Ssvc). */
uint32_t Q9X_SvcRegister(Q9X_SvcTable *table, uint32_t flags,
                         const uint8_t *records, uint32_t record_count,
                         uint32_t data);

/* Look up and run the service of a parameter block, store the error. */
uint32_t Q9X_SvcDispatch(const Q9X_SvcTable *table, uint8_t *block,
                         int system_state, void *context);

/* Little-endian access to parameter block fields. */
uint16_t Q9X_PbGet16(const uint8_t *block, uint32_t offset);
uint32_t Q9X_PbGet32(const uint8_t *block, uint32_t offset);
void Q9X_PbPut16(uint8_t *block, uint32_t offset, uint16_t value);
void Q9X_PbPut32(uint8_t *block, uint32_t offset, uint32_t value);

#endif /* Q9X86_SYSCALL_H */
