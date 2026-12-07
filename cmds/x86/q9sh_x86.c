//-------------------------------------------------------------------------------------------------
// File:         q9sh_x86.c
//
// Description:  Interactive Q9 shell (module "q9sh") for the pure Q9 x86 image: reads command
//               lines via Q$ReadLn on path 0, supports built-in commands (help, ver, set, unset,
//               env, wait, kill, exit), I/O redirection (<, >, >>), background execution (&),
//               and forks external program modules from the module directory (echo, mdir, mfree,
//               procs, ...). Position-independent code without global variables.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rt_x86.h"

#define LINE_MAX        256U
#define MAX_ENV         16U
#define ENV_LEN         64U
#define PATH_MAX_LEN    64U

typedef struct {
    char line[LINE_MAX];
    char cmd[PATH_MAX_LEN];
    char args[LINE_MAX];
    char redir_in[PATH_MAX_LEN];
    char redir_out[PATH_MAX_LEN];
    char env[MAX_ENV][ENV_LEN];
    uint32_t env_count;
    uint32_t last_status;
    int quit;
} Q9SH_State;

#pragma GCC visibility push(hidden)

static int is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static uint32_t parse_u32(const char *s, int *ok)
{
    uint32_t v = 0U;
    uint32_t n = 0U;

    while (*s >= '0' && *s <= '9') {
        v = v * 10U + (uint32_t)(*s - '0');
        ++s;
        ++n;
    }
    if (ok != 0)
        *ok = (n > 0U && (*s == '\0' || is_space(*s)));
    return v;
}

static void copy_str(char *dst, uint32_t max, const char *src, uint32_t len)
{
    uint32_t i;

    if (max == 0U)
        return;
    if (len >= max)
        len = max - 1U;
    for (i = 0U; i < len; ++i)
        dst[i] = src[i];
    dst[len] = '\0';
}

static int env_match_name(const char *entry, const char *name, uint32_t nlen)
{
    uint32_t i;

    for (i = 0U; i < nlen; ++i) {
        if (entry[i] != name[i])
            return 0;
    }
    return entry[nlen] == '=';
}

static void env_set(Q9SH_State *st, const char *expr)
{
    uint32_t eq = 0U;
    uint32_t i;

    while (expr[eq] != '\0' && expr[eq] != '=')
        ++eq;
    if (eq == 0U || expr[eq] != '=') {
        q9_putln(Q9_PATH_STDERR, "usage: set NAME=VALUE");
        return;
    }
    for (i = 0U; i < st->env_count; ++i) {
        if (env_match_name(st->env[i], expr, eq)) {
            copy_str(st->env[i], ENV_LEN, expr, q9_strlen(expr));
            return;
        }
    }
    if (st->env_count < MAX_ENV) {
        copy_str(st->env[st->env_count], ENV_LEN, expr, q9_strlen(expr));
        ++st->env_count;
    }
}

static void env_unset(Q9SH_State *st, const char *name)
{
    uint32_t nlen = q9_strlen(name);
    uint32_t i;

    for (i = 0U; i < st->env_count; ++i) {
        if (env_match_name(st->env[i], name, nlen)) {
            uint32_t j;
            for (j = i + 1U; j < st->env_count; ++j)
                copy_str(st->env[j - 1U], ENV_LEN, st->env[j], q9_strlen(st->env[j]));
            --st->env_count;
            return;
        }
    }
}

static int32_t redirect_path(uint32_t target_path, const char *dev_name, uint16_t mode)
{
    int32_t p = q9_open(dev_name, mode);
    int32_t saved;

    if (p < 0)
        return p;
    saved = q9_dup(target_path);
    (void)q9_close(target_path);
    (void)q9_dup((uint32_t)p);          // acquires lowest free path = target_path
    (void)q9_close((uint32_t)p);
    return saved;
}

static void restore_path(uint32_t target_path, int32_t saved)
{
    if (saved < 0)
        return;
    (void)q9_close(target_path);
    (void)q9_dup((uint32_t)saved);
    (void)q9_close((uint32_t)saved);
}

//-------------------------------------------------------------------------------------------------
// Function:     parse_line
// Description:  Parse one command line into command name, argument string, optional < / >
//               redirections and trailing '&' background flag.
// Parameter:    Q9SH_State *st                   shell state
//               int *bg                          out: 1 if trailing '&'
// Return:       int                              1 if a command was parsed, 0 for empty/comment
//-------------------------------------------------------------------------------------------------
static int parse_line(Q9SH_State *st, int *bg)
{
    const char *p = st->line;
    uint32_t alen = 0U;

    st->cmd[0] = '\0';
    st->args[0] = '\0';
    st->redir_in[0] = '\0';
    st->redir_out[0] = '\0';
    *bg = 0;

    while (*p != '\0' && is_space(*p))
        ++p;
    if (*p == '\0' || *p == '#')
        return 0;

    // First token: command name.
    {
        const char *start = p;
        while (*p != '\0' && !is_space(*p))
            ++p;
        copy_str(st->cmd, PATH_MAX_LEN, start, (uint32_t)(p - start));
    }

    // Remaining tokens: redirections (<, >, >>), trailing '&', or argument text.
    while (*p != '\0') {
        const char *tok;
        uint32_t tlen;

        while (*p != '\0' && is_space(*p))
            ++p;
        if (*p == '\0' || *p == '#')
            break;
        tok = p;
        while (*p != '\0' && !is_space(*p))
            ++p;
        tlen = (uint32_t)(p - tok);

        if (tlen == 1U && tok[0] == '&') {
            *bg = 1;
            continue;
        }
        if (tok[0] == '>' && tlen > 1U) {
            uint32_t skip = (tok[1] == '>') ? 2U : 1U;
            copy_str(st->redir_out, PATH_MAX_LEN, tok + skip, tlen - skip);
            continue;
        }
        if (tok[0] == '<' && tlen > 1U) {
            copy_str(st->redir_in, PATH_MAX_LEN, tok + 1U, tlen - 1U);
            continue;
        }
        if (alen > 0U && alen + 1U < LINE_MAX)
            st->args[alen++] = ' ';
        if (alen + tlen >= LINE_MAX)
            tlen = LINE_MAX - 1U - alen;
        memcpy(st->args + alen, tok, tlen);
        alen += tlen;
    }
    st->args[alen] = '\0';
    return 1;
}

static void run_command(Q9SH_State *st, int bg)
{
    int32_t saved_in = -1;
    int32_t saved_out = -1;

    if (st->redir_in[0] != '\0') {
        saved_in = redirect_path(Q9_PATH_STDIN, st->redir_in, Q9_READ);
        if (saved_in < 0) {
            q9_puts(Q9_PATH_STDERR, "q9sh: cannot open ");
            q9_puts(Q9_PATH_STDERR, st->redir_in);
            q9_puts(Q9_PATH_STDERR, " (error ");
            q9_putu32(Q9_PATH_STDERR, (uint32_t)(-saved_in));
            q9_putln(Q9_PATH_STDERR, ")");
            return;
        }
    }
    if (st->redir_out[0] != '\0') {
        saved_out = redirect_path(Q9_PATH_STDOUT, st->redir_out, Q9_WRITE);
        if (saved_out < 0) {
            restore_path(Q9_PATH_STDIN, saved_in);
            q9_puts(Q9_PATH_STDERR, "q9sh: cannot open ");
            q9_puts(Q9_PATH_STDERR, st->redir_out);
            q9_puts(Q9_PATH_STDERR, " (error ");
            q9_putu32(Q9_PATH_STDERR, (uint32_t)(-saved_out));
            q9_putln(Q9_PATH_STDERR, ")");
            return;
        }
    }

    if (q9_strieq(st->cmd, "exit") || q9_strieq(st->cmd, "quit")) {
        int ok = 0;
        if (st->args[0] != '\0') {
            uint32_t code = parse_u32(st->args, &ok);
            st->last_status = ok ? code : 0U;
        } else {
            st->last_status = 0U;
        }
        st->quit = 1;
    } else if (q9_strieq(st->cmd, "help")) {
        q9_putln(Q9_PATH_STDOUT, "Q9-OS/x86 q9sh built-ins: help ver set unset env wait kill exit");
        q9_putln(Q9_PATH_STDOUT, "External modules: echo mdir mfree procs");
    } else if (q9_strieq(st->cmd, "ver")) {
        q9_putln(Q9_PATH_STDOUT, "Q9-OS/x86 pure Q9 system (q9sh 0.10)");
    } else if (q9_strieq(st->cmd, "env")) {
        uint32_t i;
        for (i = 0U; i < st->env_count; ++i)
            q9_putln(Q9_PATH_STDOUT, st->env[i]);
    } else if (q9_strieq(st->cmd, "set")) {
        if (st->args[0] == '\0') {
            uint32_t i;
            for (i = 0U; i < st->env_count; ++i)
                q9_putln(Q9_PATH_STDOUT, st->env[i]);
        } else {
            env_set(st, st->args);
        }
    } else if (q9_strieq(st->cmd, "unset")) {
        env_unset(st, st->args);
    } else if (q9_strieq(st->cmd, "wait")) {
        uint32_t status = 0U;
        while (q9_wait(&status) > 0)
            st->last_status = status;
    } else if (q9_strieq(st->cmd, "kill")) {
        int ok = 0;
        uint32_t pid = parse_u32(st->args, &ok);
        if (!ok) {
            q9_putln(Q9_PATH_STDERR, "usage: kill PID");
        } else {
            int32_t rc = q9_send(pid, 2U);
            if (rc < 0) {
                q9_puts(Q9_PATH_STDERR, "kill: error ");
                q9_putu32(Q9_PATH_STDERR, (uint32_t)(-rc));
                q9_putln(Q9_PATH_STDERR, "");
            }
        }
    } else {
        uint32_t plen = q9_strlen(st->args);
        int32_t pid = q9_fork(st->cmd, st->args, plen + 1U, 3U);
        if (pid < 0) {
            q9_puts(Q9_PATH_STDERR, "q9sh: ");
            q9_puts(Q9_PATH_STDERR, st->cmd);
            q9_puts(Q9_PATH_STDERR, ": error ");
            q9_putu32(Q9_PATH_STDERR, (uint32_t)(-pid));
            q9_putln(Q9_PATH_STDERR, "");
            st->last_status = (uint32_t)(-pid);
        } else if (bg) {
            q9_puts(Q9_PATH_STDOUT, "&");
            q9_putu32(Q9_PATH_STDOUT, (uint32_t)pid);
            q9_putln(Q9_PATH_STDOUT, "");
        } else {
            for (;;) {
                uint32_t status = 0U;
                int32_t got = q9_wait(&status);
                if (got == pid) {
                    st->last_status = status;
                    break;
                }
                if (got < 0)
                    break;
            }
        }
    }

    restore_path(Q9_PATH_STDOUT, saved_out);
    restore_path(Q9_PATH_STDIN, saved_in);
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    Q9SH_State *st = (Q9SH_State *)state;

    (void)fp;
    memset(st, 0, sizeof(*st));
    env_set(st, "SHELL=q9sh");
    env_set(st, "TERM=/term");

    q9_putln(Q9_PATH_STDOUT, "Q9-OS/x86 q9sh ready (type 'help' or 'exit')");
    while (!st->quit) {
        int32_t n;
        int bg = 0;

        q9_puts(Q9_PATH_STDOUT, "q9$ ");
        n = q9_readln(Q9_PATH_STDIN, st->line, LINE_MAX - 1U);
        if (n < 0) {
            if (-n == (int32_t)Q9_ERR_EOF)
                break;
            continue;
        }
        st->line[(uint32_t)n] = '\0';
        if (parse_line(st, &bg))
            run_command(st, bg);
    }
    return (int32_t)st->last_status;
}

#pragma GCC visibility pop
