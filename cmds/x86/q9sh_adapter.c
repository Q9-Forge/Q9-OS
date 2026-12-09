// Q9SH adapter for the x86/Xtensa user runtime. Shell parsing and execution live in cmds/q9sh/q9sh.c.
#include "q9rt_x86.h"

#define Q9SH_ARG_MAX  32U
#define Q9SH_ENV_MAX  24U
#define Q9SH_LINE_MAX 256U
#define Q9SH_ENV_LEN  96U
#define Q9SH_MARK     0xFCU

extern int q9sh_run(void *state, int argc, char **argv, char **inherited, long inherited_count);
extern long q9_mkparam(char *buf, long size, char *prog, char *args, char **env, long envc);

static uint32_t read_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

long q9sh_platform_load(char *name, long mode)
{
    const void *head = 0;
    int32_t rc = q9_load_module(name, (uint32_t)mode, &head);
    if (rc < 0)
        return rc;
    return (long)(uintptr_t)head;
}

long q9sh_platform_fork(char *mod, char *args, char *par, long par_size,
                        char **env, long env_count)
{
    long size;
    if (q9_strieq(mod, "q9sh")) {
        size = q9_mkparam(par, par_size, mod, args, env, env_count);
        if (size < 0)
            return -(long)Q9_ERR_BNAM;
        return q9_fork(mod, par, (uint32_t)size, 3U);
    }
    return q9_fork(mod, args, q9_strlen(args) + 1U, 3U);
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    char argbuf[Q9SH_LINE_MAX];
    char envbuf[Q9SH_ENV_MAX][Q9SH_ENV_LEN];
    char *argv[Q9SH_ARG_MAX];
    char *envp[Q9SH_ENV_MAX];
    const uint8_t *params = fp ? (const uint8_t *)fp->params : 0;
    uint32_t size = fp ? fp->param_size : 0U;
    uint32_t args_end = 0U, marker = size, env_start, i, argc = 1U, envc = 0U;

    argv[0] = (char *)"q9sh";
    for (i = 0U; i < size; ++i) {
        if (params[i] == Q9SH_MARK && i + 6U <= size && params[i + 1U] == 0U &&
            read_be32(params + i + 2U) == i + 6U && read_be32(params + i + 2U) < size) {
            marker = i;
            break;
        }
    }
    while (args_end < size && params[args_end] != 0U && params[args_end] != '\r')
        ++args_end;
    if (marker != size) {
        env_start = args_end;
        if (env_start < size && params[env_start] == 0U) ++env_start;
        if (env_start < size && params[env_start] == '\r') ++env_start;
        while (env_start < marker && params[env_start] == 0U) ++env_start;
        i = env_start;
        while (i < marker && envc < Q9SH_ENV_MAX) {
            uint32_t start;
            while (i < marker && (params[i] == ' ' || params[i] == 0U || params[i] == '\r'))
                ++i;
            if (i >= marker) break;
            start = i;
            while (i < marker && params[i] != ' ' && params[i] != 0U && params[i] != '\r')
                ++i;
            if (i > start && i - start < Q9SH_ENV_LEN) {
                uint32_t n = i - start, j;
                for (j = 0U; j < n; ++j) envbuf[envc][j] = (char)params[start + j];
                envbuf[envc][n] = '\0';
                envp[envc] = envbuf[envc];
                ++envc;
            }
        }
    } else {
        marker = size;
    }
    if (args_end > sizeof(argbuf) - 1U)
        args_end = sizeof(argbuf) - 1U;
    for (i = 0U; i < args_end; ++i)
        argbuf[i] = (char)params[i];
    argbuf[args_end] = '\0';
    i = 0U;
    while (i < args_end && argc < Q9SH_ARG_MAX) {
        uint32_t start;
        while (i < args_end && (argbuf[i] == ' ' || argbuf[i] == '\t')) ++i;
        if (i >= args_end) break;
        start = i;
        while (i < args_end && argbuf[i] != ' ' && argbuf[i] != '\t') ++i;
        if (i < args_end) argbuf[i++] = '\0';
        argv[argc++] = &argbuf[start];
    }
    return q9sh_run(state, (int)argc, argv, envp, (long)envc);
}
