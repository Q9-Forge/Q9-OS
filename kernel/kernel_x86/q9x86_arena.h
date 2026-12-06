//-------------------------------------------------------------------------------------------------
// File:         q9x86_arena.h
//
// Description:  System memory arena: address-sorted free list with 16-byte granularity
//               (Q$SRqMem/Q$SRtMem style, the caller keeps the block size).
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
// 26-12-06| 0.11| Forward Q9X_Arena types and API to kernel_common/q9k_arena               | gud
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_ARENA_H
#define Q9X86_ARENA_H

#include "../kernel_common/q9k_arena.h"

#define Q9X_ARENA_GRANULE    Q9K_ARENA_GRANULE

typedef Q9K_ArenaBlock Q9X_ArenaBlock;
typedef Q9K_Arena      Q9X_Arena;

#define Q9X_ArenaInit        q9k_arena_init
#define Q9X_ArenaAddRegion   q9k_arena_add_region
#define Q9X_ArenaAlloc       q9k_arena_alloc
#define Q9X_ArenaFree        q9k_arena_free
#define Q9X_ArenaLargestFree q9k_arena_largest_free

#endif /* Q9X86_ARENA_H */
