//-------------------------------------------------------------------------------------------------
// File:         q9rt.h
//
// Description:  Position-independent user-state runtime for Q9 32-bit user programs: fork parameter
//               record layout, Q9 system call wrappers and small freestanding string/number
//               helpers. No global variables; per-process mutable state lives in the static data
//               area passed by the port entry trampoline at process entry.
// Owner:        gud / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
// 26-12-07| 0.11| Add q9_chgdir, q9_makdir, q9_delete, q9_seek, q9_load (step 2)           | gud
// 26-12-07| 0.12| Add getstat/setstat, link/unlink, time, suser, crc, hex helpers (step 3) | gud
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9RT_H
#define Q9RT_H

#include <stddef.h>
#include <stdint.h>
#include "q9errno.h"
#include "q9endian.h"

#define Q9_READ         1U
#define Q9_WRITE        2U
#define Q9_UPDATE       3U
#define Q9_EXEC         4U
#define Q9_DIR          0x80U

#define Q9_PATH_STDIN   0U
#define Q9_PATH_STDOUT  1U
#define Q9_PATH_STDERR  2U

#pragma GCC visibility push(hidden)

// Shared Q9 fork-parameter record placed at the top of the process memory block.
typedef struct {
    uint32_t proc_id;                   // 0x00 process ID
    uint32_t owner;                     // 0x04 group.user
    uint16_t priority;                  // 0x08 priority
    uint16_t paths;                     // 0x0A inherited path count
    uint32_t param_size;                // 0x0C parameter string size in bytes
    uint32_t mem_size;                  // 0x10 total process memory size
    const char *params;                 // 0x14 pointer to parameter copy
    uint32_t mem_end;                   // 0x18 end of process memory
    const void *mod_head;               // 0x1C module header address
} Q9X_ForkParam;

// Memory statistics returned by q9_gblkmp.
typedef struct {
    uint32_t granule;
    uint32_t free_segs;
    uint32_t total_bytes;
    uint32_t free_bytes;
} Q9X_MemInfo;

// Low-level syscall entry (port syscall entry).
uint32_t q9rt_syscall(void *block);

// Session entry points for native and parameter-block targets.
#if UINTPTR_MAX > 0xFFFFFFFFu
int32_t q9_main_native(const char *params, uint32_t size);
#endif
int32_t q9_main(void *state, const Q9X_ForkParam *fp);

// ---- Q9 32-bit I/O and kernel service wrappers ----
int32_t q9_open(const char *name, uint16_t mode);
int32_t q9_create(const char *name, uint16_t mode, uint32_t perm);
int32_t q9_close(uint32_t path);
int32_t q9_dup(uint32_t path);
int32_t q9_read(uint32_t path, void *buf, uint32_t count);
int32_t q9_ready(uint32_t path);
int32_t q9_readkey(uint32_t path, void *buf, uint32_t count);
struct q9_line;
int32_t q9_readedit(uint32_t path, struct q9_line *line);
int32_t q9_readprompt(uint32_t path, void *buf, uint32_t count);
int32_t q9_readln(uint32_t path, void *buf, uint32_t count);
int32_t q9_getcwd(char *buf, uint32_t size);
int32_t q9_write(uint32_t path, const void *buf, uint32_t count);
int32_t q9_perr(uint32_t path, uint32_t error);
int32_t q9_writln(uint32_t path, const void *buf, uint32_t count);
int32_t q9_seek(uint32_t path, uint32_t pos);
int32_t q9_chgdir(const char *name, uint16_t mode);
int32_t q9_makdir(const char *name, uint16_t mode, uint32_t perm);
int32_t q9_delete(const char *name, uint16_t mode);
int32_t q9_getstat(uint32_t path, uint16_t code, void *param);
int32_t q9_setstat(uint32_t path, uint16_t code, const void *param);
int32_t q9_getopt(uint32_t path, char *buf);
int32_t q9_setopt(uint32_t path, char *buf);
int32_t q9_fork_load(const char *name, const char *args, uint32_t length, uint16_t paths);
int32_t q9_load_module(const char *name, uint32_t mode, const void **head);
static inline int32_t q9_load(const char *name, uint32_t mode)
{ return q9_load_module(name, mode, 0); }
int32_t q9_link(const char *name, uint16_t tylan, const void **head);
int32_t q9_unlink(const void *head);
int32_t q9_time(uint32_t *seconds, uint32_t *ticks);
int32_t q9_stime(uint32_t seconds);
int32_t q9_power(uint32_t operation);
int32_t q9_suser(uint32_t uid);
int32_t q9_crc(const void *start, uint32_t count, uint32_t *accum);
int32_t q9_fork(const char *name, const char *params, uint32_t parsize, uint16_t paths);
int32_t q9_wait(uint32_t *status);
int32_t q9_sleep(uint32_t ticks);
int32_t q9_send(uint32_t pid, uint32_t sig);
int32_t q9_id(uint32_t *pid, uint16_t *prio);
void    q9_exit(uint32_t status);

int32_t q9_gblkmp(Q9X_MemInfo *info);
int32_t q9_gmoddr(void *buf, uint32_t *count);
int32_t q9_gprdbt(void *buf, uint32_t *count);
int32_t q9_gprdsc(uint32_t pid, uint32_t type, void *buf, uint32_t *count);

// ---- freestanding helpers ----
void    *memset(void *d, int c, size_t n);
void    *memcpy(void *d, const void *s, size_t n);
uint32_t q9_strlen(const char *s);
int      q9_streq(const char *a, const char *b);
int      q9_strieq(const char *a, const char *b);
void     q9_puts(uint32_t path, const char *s);
void     q9_putln(uint32_t path, const char *s);
void     q9_putu32(uint32_t path, uint32_t v);
void     q9_puthex8(uint32_t path, uint8_t v);
void     q9_puthex16(uint32_t path, uint16_t v);
void     q9_puthex32(uint32_t path, uint32_t v);

#pragma GCC visibility pop

#endif
