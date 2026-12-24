//-------------------------------------------------------------------------------------------------
// File:         q9rt.c
//
// Description:  Position-independent user-state runtime for Q9 32-bit user programs: Q9 I/O and
//               kernel system call wrappers plus freestanding string and formatting helpers.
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

#include "q9rt.h"
#include "q9readln.h"
#include "q9iosvc_32.h"
#include "q9k_svcnum.h"
#include "q9k_module.h"

#pragma GCC visibility push(hidden)

static void pb_init(uint8_t *b, uint32_t total, uint16_t code, uint16_t edition, uint32_t size)
{
    uint32_t i;

    for (i = 0U; i < total; ++i)
        b[i] = 0U;
    q9_putle16(b, Q9_PB_CODE, code);
    q9_putle16(b, Q9_PB_EDITION, edition);
    q9_putle32(b, Q9_PB_PARAM_SIZE, size);
}

void *memset(void *d, int c, size_t n)
{
    uint8_t *p = (uint8_t *)d;
    size_t i;

    for (i = 0U; i < n; ++i)
        p[i] = (uint8_t)c;
    return d;
}

void *memcpy(void *d, const void *s, size_t n)
{
    uint8_t *dp = (uint8_t *)d;
    const uint8_t *sp = (const uint8_t *)s;
    size_t i;

    for (i = 0U; i < n; ++i)
        dp[i] = sp[i];
    return d;
}

uint32_t q9_strlen(const char *s)
{
    uint32_t n = 0U;

    while (s[n] != '\0')
        ++n;
    return n;
}

int q9_streq(const char *a, const char *b)
{
    uint32_t i = 0U;

    while (a[i] != '\0' && a[i] == b[i])
        ++i;
    return a[i] == b[i];
}

int q9_strieq(const char *a, const char *b)
{
    uint32_t i = 0U;

    for (;; ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z')
            ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
            cb = (char)(cb - 'A' + 'a');
        if (ca != cb)
            return 0;
        if (ca == '\0')
            return 1;
    }
}

int32_t q9_open(const char *name, uint16_t mode)
{
    uint8_t b[32];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_OPEN, 1U, Q9_IO_OPEN_SIZE);
    q9_putle32(b, Q9_IO_OPEN_NAME, (uint32_t)(uintptr_t)name);
    q9_putle16(b, Q9_IO_OPEN_MODE, mode);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : (int32_t)q9_getle32(b, Q9_IO_OPEN_PATH);
}

int32_t q9_create(const char *name, uint16_t mode, uint32_t perm)
{
    uint8_t b[32];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_CREATE, 1U, Q9_IO_CREATE_SIZE);
    q9_putle32(b, Q9_IO_CREATE_NAME, (uint32_t)(uintptr_t)name);
    q9_putle16(b, Q9_IO_CREATE_MODE, mode);
    q9_putle32(b, Q9_IO_CREATE_PERM, perm);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : (int32_t)q9_getle32(b, Q9_IO_CREATE_PATH);
}

int32_t q9_close(uint32_t path)
{
    uint8_t b[24];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_CLOSE, 1U, Q9_IO_CLOSE_SIZE);
    q9_putle32(b, Q9_IO_CLOSE_PATH, path);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : 0;
}

int32_t q9_dup(uint32_t path)
{
    uint8_t b[32];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_DUP, 1U, Q9_IO_DUP_SIZE);
    q9_putle32(b, Q9_IO_DUP_PATH, path);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : (int32_t)q9_getle32(b, Q9_IO_DUP_NEW_PATH);
}

int32_t q9_read(uint32_t path, void *buf, uint32_t count)
{
    uint8_t b[32];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_READ, 1U, Q9_IO_READ_SIZE);
    q9_putle32(b, Q9_IO_READ_PATH, path);
    q9_putle32(b, Q9_IO_READ_BUFFER, (uint32_t)(uintptr_t)buf);
    q9_putle32(b, Q9_IO_READ_COUNT, count);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : (int32_t)q9_getle32(b, Q9_IO_READ_COUNT);
}

/* An intercept enters with a saved frame and returns via Q$RTE. */
static void prompt_intercept(void)
{
    uint8_t block[Q9X_PB_MAXSIZE];
    pb_init(block,sizeof(block),Q9_SVC_RTE,1,sizeof(block));
    q9rt_syscall(block);
    for (;;) {}
}

static void prompt_handler(int enable)
{
    uint8_t block[Q9X_PB_MAXSIZE];
    pb_init(block,sizeof(block),Q9_SVC_ICPT,1,sizeof(block));
    if (enable) q9_putle32(block,Q9X_ICPT_FUNCTION,(uintptr_t)prompt_intercept);
    q9rt_syscall(block);
}

int32_t q9_ready(uint32_t path)
{
    uint32_t avail = 0U;
    int32_t rc = q9_getstat(path, 1U, &avail);
    return rc < 0 ? rc : (int32_t)avail;
}

int32_t q9_readkey(uint32_t path, void *buf, uint32_t count)
{
    prompt_handler(1);
    int32_t n = q9_read(path,buf,count);
    prompt_handler(0);
    return n;
}

int32_t q9_readedit(uint32_t path, struct q9_line *line)
{
    prompt_handler(1);
    uint8_t b[32];
    pb_init(b,sizeof(b),Q9_IO_READLN,Q9_READLN_EDIT,Q9_IO_READLN_SIZE);
    q9_putle32(b,Q9_IO_READLN_PATH,path);
    q9_putle32(b,Q9_IO_READLN_BUFFER,(uintptr_t)line);
    q9_putle32(b,Q9_IO_READLN_COUNT,sizeof(*line));
    uint32_t err = q9rt_syscall(b);
    int32_t n = err ? -(int32_t)err : (int32_t)q9_getle32(b,Q9_IO_READLN_COUNT);
    prompt_handler(0);
    return n;
}

int32_t q9_readprompt(uint32_t path, void *buf, uint32_t count)
{
    prompt_handler(1);
    int32_t n = q9_readln(path,buf,count);
    prompt_handler(0);
    return n;
}

int32_t q9_getcwd(char *buf, uint32_t size)
{
    int32_t fd;
    int32_t rc;
    char tmp[256];
    uint32_t i;

    if (!buf || size == 0U)
        return -(int32_t)Q9_ERR_BNAM;
    fd = q9_open(".", Q9_DIR | Q9_READ);
    if (fd < 0)
        return fd;
    rc = q9_getstat((uint32_t)fd, 0x0fU, tmp);
    q9_close((uint32_t)fd);
    if (rc < 0)
        return rc;
    for (i = 0U; i + 1U < size && tmp[i] != '\0'; ++i)
        buf[i] = tmp[i];
    buf[i] = '\0';
    return 0;
}

int32_t q9_readln(uint32_t path, void *buf, uint32_t count)
{
    uint8_t b[32];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_READLN, 1U, Q9_IO_READLN_SIZE);
    q9_putle32(b, Q9_IO_READLN_PATH, path);
    q9_putle32(b, Q9_IO_READLN_BUFFER, (uint32_t)(uintptr_t)buf);
    q9_putle32(b, Q9_IO_READLN_COUNT, count);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : (int32_t)q9_getle32(b, Q9_IO_READLN_COUNT);
}

int32_t q9_write(uint32_t path, const void *buf, uint32_t count)
{
    uint8_t b[32];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_WRITE, 1U, Q9_IO_WRITE_SIZE);
    q9_putle32(b, Q9_IO_WRITE_PATH, path);
    q9_putle32(b, Q9_IO_WRITE_BUFFER, (uint32_t)(uintptr_t)buf);
    q9_putle32(b, Q9_IO_WRITE_COUNT, count);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : (int32_t)q9_getle32(b, Q9_IO_WRITE_COUNT);
}

int32_t q9_perr(uint32_t path,uint32_t error)
{
    uint8_t b[20];
    pb_init(b,sizeof b,Q9_IO_PERR,1,sizeof b);
    q9_putle32(b,12,path);
    q9_putle32(b,16,error);
    return -(int32_t)q9rt_syscall(b);
}

int32_t q9_writln(uint32_t path, const void *buf, uint32_t count)
{
    uint8_t b[32];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_WRITLN, 1U, Q9_IO_WRITLN_SIZE);
    q9_putle32(b, Q9_IO_WRITLN_PATH, path);
    q9_putle32(b, Q9_IO_WRITLN_BUFFER, (uint32_t)(uintptr_t)buf);
    q9_putle32(b, Q9_IO_WRITLN_COUNT, count);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : (int32_t)q9_getle32(b, Q9_IO_WRITLN_COUNT);
}

int32_t q9_seek(uint32_t path, uint32_t pos)
{
    uint8_t b[24];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_SEEK, 1U, Q9_IO_SEEK_SIZE);
    q9_putle32(b, Q9_IO_SEEK_PATH, path);
    q9_putle32(b, Q9_IO_SEEK_OFFSET, pos);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : 0;
}

int32_t q9_chgdir(const char *name, uint16_t mode)
{
    uint8_t b[24];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_CHGDIR, 1U, Q9_IO_CHGDIR_SIZE);
    q9_putle32(b, Q9_IO_CHGDIR_NAME, (uint32_t)(uintptr_t)name);
    q9_putle16(b, Q9_IO_CHGDIR_MODE, mode);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : 0;
}

int32_t q9_makdir(const char *name, uint16_t mode, uint32_t perm)
{
    uint8_t b[32];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_MAKDIR, 1U, Q9_IO_MAKDIR_SIZE);
    q9_putle32(b, Q9_IO_MAKDIR_NAME, (uint32_t)(uintptr_t)name);
    q9_putle16(b, Q9_IO_MAKDIR_MODE, mode);
    q9_putle32(b, Q9_IO_MAKDIR_PERM, perm);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : 0;
}

int32_t q9_delete(const char *name, uint16_t mode)
{
    uint8_t b[24];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_DELETE, 1U, Q9_IO_DELETE_SIZE);
    q9_putle32(b, Q9_IO_DELETE_NAME, (uint32_t)(uintptr_t)name);
    q9_putle16(b, Q9_IO_DELETE_MODE, mode);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : 0;
}

int32_t q9_getstat(uint32_t path, uint16_t code, void *param)
{
    uint8_t b[24];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_GETSTAT, 1U, Q9_IO_GETSTAT_SIZE);
    q9_putle32(b, Q9_IO_GETSTAT_PATH, path);
    q9_putle16(b, Q9_IO_GETSTAT_CODE, code);
    q9_putle32(b, Q9_IO_GETSTAT_PARAM, (uint32_t)(uintptr_t)param);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : 0;
}

int32_t q9_setstat(uint32_t path, uint16_t code, const void *param)
{
    uint8_t b[24];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_IO_SETSTAT, 1U, Q9_IO_SETSTAT_SIZE);
    q9_putle32(b, Q9_IO_SETSTAT_PATH, path);
    q9_putle16(b, Q9_IO_SETSTAT_CODE, code);
    q9_putle32(b, Q9_IO_SETSTAT_PARAM, (uint32_t)(uintptr_t)param);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : 0;
}

int32_t q9_getopt(uint32_t path, char *buf)
{ return q9_getstat(path, 0U, buf); }

int32_t q9_setopt(uint32_t path, char *buf)
{ return q9_setstat(path, 0U, buf); }

int32_t q9_load_module(const char *name, uint32_t mode, const void **head)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_LOAD, 1U, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_LOAD_NAME, (uint32_t)(uintptr_t)name);
    q9_putle32(b, Q9X_LOAD_MODE, mode);
    err = q9rt_syscall(b);
    if (!err && head) *head = (const void *)(uintptr_t)q9_getle32(b, Q9X_LOAD_HEAD);
    return err != 0U ? -(int32_t)err : 0;
}

/* Fork a resident module or load it from disk, retaining only the child's link. */
int32_t q9_fork_load(const char *name, const char *args, uint32_t length, uint16_t paths)
{
    int32_t pid = q9_fork(name, args, length, paths);
    if (pid == -(int32_t)Q9_ERR_MNF) {
        const void *head = 0;
        int32_t error = q9_load_module(name, Q9_EXEC | Q9_READ, &head);
        if (error) return error;
        const char *leaf = (const char *)head + q9_getle32(head, Q9X_MH_NAME);
        pid = q9_fork(leaf, args, length, paths);
        (void)q9_unlink(head);
    }
    return pid;
}

int32_t q9_link(const char *name, uint16_t tylan, const void **head)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_LINK, 1U, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_LINK_NAME, (uint32_t)(uintptr_t)name);
    q9_putle16(b, Q9X_LINK_TYLAN, tylan);
    err = q9rt_syscall(b);
    if (err != 0U)
        return -(int32_t)err;
    if (head != 0)
        *head = (const void *)(uintptr_t)q9_getle32(b, Q9X_LINK_HEAD);
    return 0;
}

int32_t q9_unlink(const void *head)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_UNLINK, 1U, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_UNLINK_HEAD, (uint32_t)(uintptr_t)head);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : 0;
}

int32_t q9_time(uint32_t *seconds, uint32_t *ticks)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_TIME, 1U, Q9X_PB_MAXSIZE);
    err = q9rt_syscall(b);
    if (err != 0U)
        return -(int32_t)err;
    if (seconds != 0)
        *seconds = q9_getle32(b, Q9X_TIME_SECONDS);
    if (ticks != 0)
        *ticks = q9_getle32(b, Q9X_TIME_TICKS);
    return 0;
}

int32_t q9_stime(uint32_t seconds)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    pb_init(b,sizeof(b),Q9_SVC_STIME,1U,sizeof(b));
    q9_putle32(b,Q9X_TIME_SECONDS,seconds);
    return -(int32_t)q9rt_syscall(b);
}

int32_t q9_power(uint32_t operation)
{
    uint8_t block[Q9X_PB_MAXSIZE];
    pb_init(block, sizeof(block), Q9_SVC_Q9_POWER, 1U, Q9X_PB_MAXSIZE);
    q9_putle32(block, Q9X_PB_P0, operation);
    return -(int32_t)q9rt_syscall(block);
}

int32_t q9_suser(uint32_t uid)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_SUSER, 1U, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_SUSER_ID, uid);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : 0;
}

int32_t q9_crc(const void *start, uint32_t count, uint32_t *accum)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_CRC, 1U, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_CRC_START, (uint32_t)(uintptr_t)start);
    q9_putle32(b, Q9X_CRC_COUNT, count);
    q9_putle32(b, Q9X_CRC_ACCUM, accum != 0 ? *accum : 0x00FFFFFFU);
    err = q9rt_syscall(b);
    if (err != 0U)
        return -(int32_t)err;
    if (accum != 0)
        *accum = q9_getle32(b, Q9X_CRC_ACCUM);
    return 0;
}

int32_t q9_fork(const char *name, const char *params, uint32_t parsize, uint16_t paths)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_FORK, 1U, Q9X_PB_MAXSIZE);
    q9_putle16(b, Q9X_FORK_PRIORITY, 0U);
    q9_putle16(b, Q9X_FORK_PATHS, paths);
    q9_putle32(b, Q9X_FORK_NAME, (uint32_t)(uintptr_t)name);
    q9_putle32(b, Q9X_FORK_PARAMS, (uint32_t)(uintptr_t)params);
    q9_putle32(b, Q9X_FORK_MEMSIZE, 0U);
    q9_putle32(b, Q9X_FORK_PARSIZE, parsize);
    q9_putle16(b, Q9X_FORK_TYLAN, 0U);
    q9_putle16(b, Q9X_FORK_ORPHAN, 0U);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : (int32_t)q9_getle32(b, Q9X_FORK_PROCID);
}

int32_t q9_wait(uint32_t *status)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_WAIT, 1U, Q9X_PB_MAXSIZE);
    err = q9rt_syscall(b);
    if (err != 0U)
        return -(int32_t)err;
    if (status != 0)
        *status = q9_getle32(b, Q9X_WAIT_STATUS);
    return (int32_t)q9_getle32(b, Q9X_WAIT_CHILD);
}

int32_t q9_sleep(uint32_t ticks)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_SLEEP, 1U, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_SLEEP_TICKS, ticks);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : 0;
}

int32_t q9_send(uint32_t pid, uint32_t sig)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_SEND, 1U, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_SEND_PROCID, pid);
    q9_putle32(b, Q9X_SEND_SIGNAL, sig);
    err = q9rt_syscall(b);
    return err != 0U ? -(int32_t)err : 0;
}

int32_t q9_id(uint32_t *pid, uint16_t *prio)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_ID, 1U, Q9X_PB_MAXSIZE);
    err = q9rt_syscall(b);
    if (err != 0U)
        return -(int32_t)err;
    if (pid != 0)
        *pid = q9_getle32(b, Q9X_ID_PROCID);
    if (prio != 0)
        *prio = q9_getle16(b, Q9X_ID_PRIORITY);
    return 0;
}

void q9_exit(uint32_t status)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    pb_init(b, sizeof(b), Q9_SVC_EXIT, 1U, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_EXIT_STATUS, status);
    (void)q9rt_syscall(b);
    for (;;)
        ;
}

int32_t q9_gblkmp(Q9X_MemInfo *info)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_GBLKMP, 1U, Q9X_PB_MAXSIZE);
    err = q9rt_syscall(b);
    if (err != 0U)
        return -(int32_t)err;
    if (info != 0) {
        info->granule = q9_getle32(b, Q9X_GBLKMP_MIN);
        info->free_segs = q9_getle32(b, Q9X_GBLKMP_SEGS);
        info->total_bytes = q9_getle32(b, Q9X_GBLKMP_TOTAL);
        info->free_bytes = q9_getle32(b, Q9X_GBLKMP_FREE);
    }
    return 0;
}

int32_t q9_gmoddr(void *buf, uint32_t *count)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_GMODDR, 1U, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_GMODDR_BUFFER, (uint32_t)(uintptr_t)buf);
    q9_putle32(b, Q9X_GMODDR_COUNT, count != 0 ? *count : 0U);
    err = q9rt_syscall(b);
    if (count != 0)
        *count = q9_getle32(b, Q9X_GMODDR_COUNT);
    return err != 0U ? -(int32_t)err : 0;
}

int32_t q9_gprdbt(void *buf, uint32_t *count)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_GPRDBT, 1U, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_GPRDBT_BUFFER, (uint32_t)(uintptr_t)buf);
    q9_putle32(b, Q9X_GPRDBT_COUNT, count != 0 ? *count : 0U);
    err = q9rt_syscall(b);
    if (count != 0)
        *count = q9_getle32(b, Q9X_GPRDBT_COUNT);
    return err != 0U ? -(int32_t)err : 0;
}

int32_t q9_gprdsc(uint32_t pid, uint32_t type, void *buf, uint32_t *count)
{
    uint8_t b[Q9X_PB_MAXSIZE];
    uint32_t err;

    pb_init(b, sizeof(b), Q9_SVC_GPRDSC, 2U, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_GPRDSC_PROCID, pid);
    q9_putle32(b, Q9X_GPRDSC_BUFFER, (uint32_t)(uintptr_t)buf);
    q9_putle32(b, Q9X_GPRDSC_COUNT, count != 0 ? *count : 0U);
    q9_putle32(b, Q9X_GPRDSC_TYPE, type);
    err = q9rt_syscall(b);
    if (count != 0)
        *count = q9_getle32(b, Q9X_GPRDSC_COUNT);
    return err != 0U ? -(int32_t)err : 0;
}

void q9_puts(uint32_t path, const char *s)
{
    uint32_t n = q9_strlen(s);

    if (n > 0U)
        (void)q9_write(path, s, n);
}

void q9_putln(uint32_t path, const char *s)
{
    char cr = '\r';

    q9_puts(path, s);
    (void)q9_writln(path, &cr, 1U);
}

void q9_putu32(uint32_t path, uint32_t v)
{
    char buf[12];
    uint32_t i = 0U;

    if (v == 0U) {
        buf[0] = '0';
        (void)q9_write(path, buf, 1U);
        return;
    }
    while (v != 0U) {
        buf[i++] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    while (i > 0U) {
        --i;
        (void)q9_write(path, &buf[i], 1U);
    }
}

void q9_puthex8(uint32_t path, uint8_t v)
{
    char hex[2];
    uint8_t hi = (uint8_t)((v >> 4) & 0x0FU);
    uint8_t lo = (uint8_t)(v & 0x0FU);

    hex[0] = (char)(hi < 10U ? ('0' + hi) : ('a' + hi - 10));
    hex[1] = (char)(lo < 10U ? ('0' + lo) : ('a' + lo - 10));
    (void)q9_write(path, hex, 2U);
}

void q9_puthex16(uint32_t path, uint16_t v)
{
    q9_puthex8(path, (uint8_t)((v >> 8) & 0xFFU));
    q9_puthex8(path, (uint8_t)(v & 0xFFU));
}

void q9_puthex32(uint32_t path, uint32_t v)
{
    q9_puthex16(path, (uint16_t)((v >> 16) & 0xFFFFU));
    q9_puthex16(path, (uint16_t)(v & 0xFFFFU));
}

#pragma GCC visibility pop
