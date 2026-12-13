/* Service-block binding for PIPEMAN. The common manager owns all FIFO
 * state. Never retain a process stack address over Q$Sleep. */
#include "../../../include/q9errno.h"
#include "q9pipe.h"
#include "q9endian.h"
#include "q9iosvc_32.h"
#include "q9k_svcnum.h"


#define MODE_READ       0x01U
#define MODE_WRITE      0x02U

#define SS_OPT          0x00U
#define SS_READY        0x01U
#define SS_EOF          0x06U
#define SS_DEVNM        0x0EU

#pragma GCC visibility push(hidden)

static void zero_mem(void *dst, uint32_t n)
{
    uint8_t *p = (uint8_t *)dst;
    uint32_t i;

    for (i = 0U; i < n; ++i)
        p[i] = 0U;
}

static void *kalloc(size_t size)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    zero_mem(b, sizeof(b));
    q9_putle16(b, Q9_PB_CODE, Q9_SVC_SRQMEM);
    q9_putle16(b, Q9_PB_EDITION, 1U);
    q9_putle32(b, Q9_PB_PARAM_SIZE, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_MEM_SIZE, size);
    if (q9pipex_kcall(b) != Q9_ERR_OK)
        return 0;
    return (void *)(uintptr_t)q9_getle32(b, Q9X_MEM_PTR);
}

static void kfree(void *ptr, size_t size)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    if (ptr == 0 || size == 0U)
        return;
    zero_mem(b, sizeof(b));
    q9_putle16(b, Q9_PB_CODE, Q9_SVC_SRTMEM);
    q9_putle16(b, Q9_PB_EDITION, 1U);
    q9_putle32(b, Q9_PB_PARAM_SIZE, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_MEM_PTR, (uint32_t)(uintptr_t)ptr);
    q9_putle32(b, Q9X_MEM_SIZE, size);
    (void)q9pipex_kcall(b);
}

static void sleep_tick(void)
{
    uint8_t b[Q9X_PB_MAXSIZE];

    zero_mem(b, sizeof(b));
    q9_putle16(b, Q9_PB_CODE, Q9_SVC_SLEEP);
    q9_putle16(b, Q9_PB_EDITION, 1U);
    q9_putle32(b, Q9_PB_PARAM_SIZE, Q9X_PB_MAXSIZE);
    q9_putle32(b, Q9X_SLEEP_TICKS, 1U);
    (void)q9pipex_kcall(b);
}

static const char *pipe_name(const char *path)
{
    if (!path) return "";
    if (*path != '/') return path;
    ++path;
    while (*path && *path != '/') ++path;
    return *path ? path + 1 : path;
}

/* The I/O manager counts the images of a pipe path itself (Q9_PD_LAST_CLOSE, set on open): a
 * process that closes its copy of a path while another one waits in a read on it must not wait
 * for the path lock, or the reader never sees end of file (a shell closing its end of a pipeline
 * after the fork). The manager takes that count before every request instead of its own
 * dup/close bookkeeping. */
static void take_users(Q9PIPEX_State *st, Q9PIPEX_PathDesc *pd)
{
    (void)q9_pipe_users(st->manager, pd->endpoint, pd->com.open_count ? pd->com.open_count : 1U);
}

static unsigned transfer(Q9PIPEX_State *st, Q9PIPEX_PathDesc *pd, uint8_t *block, unsigned op)
{
    int reading = op == Q9P_READ || op == Q9P_READLN;
    unsigned position = reading ? Q9_IO_READ_COUNT : Q9_IO_WRITE_COUNT;
    unsigned size = q9_getle32(block, position);
    uint8_t *bytes = (void *)(uintptr_t)q9_getle32(block, reading ? Q9_IO_READ_BUFFER : Q9_IO_WRITE_BUFFER);
    unsigned progress = 0;
    for (;;) {
        struct q9_pipe_job job;
        job.pid = pd->com.cur_process;
        job.path = pd->endpoint;
        job.operation = op;
        job.count = size - progress;
        job.data = progress ? bytes + progress : bytes;
        take_users(st, pd);
        int result = q9_pipe_try(st->manager, &job);
        progress += job.progress;
        if (result != Q9_PIPE_AGAIN) {
            q9_putle32(block,position,progress);
            return result < 0 && !(result == -211 && progress) ? (unsigned)-result : 0;
        }
        sleep_tick();
    }
}

static unsigned pipe_getstat(Q9PIPEX_State *st, uint8_t *block, Q9PIPEX_PathDesc *pd)
{
    uint16_t code = q9_getle16(block, Q9_IO_GETSTAT_CODE);
    uint8_t *param = (uint8_t *)(uintptr_t)q9_getle32(block, Q9_IO_GETSTAT_PARAM);
    uint32_t i;
    if (code == SS_OPT) {
        if (!param) return Q9_ERR_PARAM;
        zero_mem(param,32);
        param[0] = Q9_DT_PIPE;
        return 0;
    }
    if (code == SS_DEVNM) {
        const char *name;
        if (param == 0 || pd->com.dev == 0 || pd->com.dev->desc_module == 0)
            return Q9_ERR_PARAM;
        name = (const char *)pd->com.dev->desc_module + pd->com.dev->desc_module->name;
        for (i = 0U; i < 31U && name[i] != '\0'; ++i)
            param[i] = (uint8_t)name[i];
        param[i] = 0U;
        return Q9_ERR_OK;
    }
    take_users(st, pd);
    int result = st->ops.status(st->manager,pd->endpoint,code,0,0,0);
    if (result < 0) return (unsigned)-result;
    if (param && code != SS_EOF) q9_putle32(param,0,(uint32_t)result);
    return 0;
}

uint32_t q9pipex_dispatch(Q9PIPEX_State *st, uint32_t index, uint8_t *block, void *arg)
{
    Q9PIPEX_PathDesc *pd = arg;
    if (index == Q9_FM_ATTACH) {
        if (st->ops.abi == Q9_PIPE_ABI) return 0;
        struct q9_pipe_services services;
        services.allocate = kalloc;
        services.release = kfree;
        return -q9_pipe_init(st->manager,sizeof(st->manager),Q9PIPEX_BUF_SIZE,&services,&st->ops);
    }
    if (index == Q9_FM_DETACH) {
        Q9_DevList *dev = arg;
        if (dev->intended_users == 1) q9_pipe_discard_unused(st->manager);
        return 0;
    }
    if (index == Q9_FM_OPEN || index == Q9_FM_CREATE) {
        int error = st->ops.open(st->manager,pipe_name((const char *)pd->com.name),pd->com.mode & 0x83U,&pd->endpoint);
        if (!error) pd->com.state |= Q9_PD_LAST_CLOSE;
        return -error;
    }
    if (index == Q9_FM_DUP) return -st->ops.reference(st->manager,pd->endpoint,1);
    if (index == Q9_FM_CLOSE) {
        if (pd->com.open_count) return -st->ops.reference(st->manager,pd->endpoint,-1);
        (void)q9_pipe_users(st->manager, pd->endpoint, 1U);   // the last image goes now
        return -st->ops.close(st->manager,pd->endpoint);
    }
    if (index == Q9_FM_READ) return transfer(st,pd,block,Q9P_READ);
    if (index == Q9_FM_READLN) return transfer(st,pd,block,Q9P_READLN);
    if (index == Q9_FM_WRITE) return transfer(st,pd,block,Q9P_WRITE);
    if (index == Q9_FM_WRITLN) return transfer(st,pd,block,Q9P_WRITLN);
    if (index == Q9_FM_GETSTAT) return pipe_getstat(st,block,pd);
    return Q9_ERR_UNKSVC;
}
#pragma GCC visibility pop
