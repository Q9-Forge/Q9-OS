//-------------------------------------------------------------------------------------------------
// File:         q9sh_x86.c
//
// Description:  Interactive Q9 shell (module "q9sh") for the pure Q9 x86 image: reads command
//               lines via Q$ReadLn on path 0, supports built-in commands (help, ver, chd, chx,
//               set, unset, env, wait, kill, exit), I/O redirection (<, >, >>), pipelines
//               (cmd1 | cmd2 over /pipe), background execution (&), and forks external modules
//               (with automatic Q$Load from the execution directory /dd/CMDS on QErr$MNF).
//               Position-independent code without global variables.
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
// 26-12-07| 0.11| Add chd/chx, file redirection (>file), pipelines (|), and Q$Load fallback| gud
// 26-12-07| 0.12| Add script file execution (e.g. q9sh /dd/SYS/startup) and '*' comments   | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rt_x86.h"
#ifndef Q9_PLATFORM_NAME
#define Q9_PLATFORM_NAME "x86"
#endif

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
    char cmd2[PATH_MAX_LEN];
    char args2[LINE_MAX];
    char env[MAX_ENV][ENV_LEN];
    uint32_t env_count;
    uint32_t last_status;
    uint32_t pipe_seq;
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

static int32_t redirect_fd(uint32_t target_path, uint32_t new_path)
{
    int32_t saved = q9_dup(target_path);

    (void)q9_close(target_path);
    (void)q9_dup(new_path);             // acquires lowest free path = target_path
    return saved;
}

static int32_t redirect_open(uint32_t target_path, const char *name, uint16_t mode, int create_out)
{
    int32_t p;
    int32_t saved;

    if (create_out) {
        (void)q9_delete(name, Q9_WRITE);
        p = q9_create(name, mode, 0x3FU);
        if (p < 0)
            p = q9_open(name, mode);
    } else {
        p = q9_open(name, mode);
    }
    if (p < 0)
        return p;
    saved = redirect_fd(target_path, (uint32_t)p);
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

// Fork a program module; if not in memory (QErr$MNF), attempt Q$Load from execution directory.
static int32_t fork_with_load(const char *cmd, const char *args)
{
    uint32_t plen = q9_strlen(args);
    int32_t pid = q9_fork(cmd, args, plen + 1U, 3U);

    if (pid == -(int32_t)Q9_ERR_MNF) {
        const void *loaded = 0;
        int32_t error = q9_load_module(cmd, Q9_EXEC | Q9_READ, &loaded);
        if (error) return error;
        {
            const char *name = cmd;
            for (const char *p = cmd; *p; ++p)
                if (*p == '/') name = p + 1;
            pid = q9_fork(name, args, plen + 1U, 3U);
            (void)q9_unlink(loaded);
        }
    }
    return pid;
}

static void parse_simple(const char *src, char *cmd, char *args,
                         char *redir_in, char *redir_out, int *bg)
{
    const char *p = src;
    uint32_t alen = 0U;

    cmd[0] = '\0';
    args[0] = '\0';
    if (redir_in != 0)
        redir_in[0] = '\0';
    if (redir_out != 0)
        redir_out[0] = '\0';
    if (bg != 0)
        *bg = 0;

    while (*p != '\0' && is_space(*p))
        ++p;
    if (*p == '\0' || *p == '#' || *p == '*')
        return;

    {
        const char *start = p;
        while (*p != '\0' && !is_space(*p))
            ++p;
        copy_str(cmd, PATH_MAX_LEN, start, (uint32_t)(p - start));
    }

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

        if (bg != 0 && tlen == 1U && tok[0] == '&') {
            *bg = 1;
            continue;
        }
        if (redir_out != 0 && tok[0] == '>' && tlen > 1U) {
            uint32_t skip = (tok[1] == '>') ? 2U : 1U;
            copy_str(redir_out, PATH_MAX_LEN, tok + skip, tlen - skip);
            continue;
        }
        if (redir_in != 0 && tok[0] == '<' && tlen > 1U) {
            copy_str(redir_in, PATH_MAX_LEN, tok + 1U, tlen - 1U);
            continue;
        }
        if (alen > 0U && alen + 1U < LINE_MAX)
            args[alen++] = ' ';
        if (alen + tlen >= LINE_MAX)
            tlen = LINE_MAX - 1U - alen;
        memcpy(args + alen, tok, tlen);
        alen += tlen;
    }
    args[alen] = '\0';
}

static void build_pipe_name(char *out, uint32_t seq)
{
    const char *pfx = "/pipe/sh";
    uint32_t i = 0U;
    char digits[12];
    uint32_t d = 0U;

    while (pfx[i] != '\0') {
        out[i] = pfx[i];
        ++i;
    }
    if (seq == 0U) {
        digits[d++] = '0';
    } else {
        while (seq != 0U) {
            digits[d++] = (char)('0' + (seq % 10U));
            seq /= 10U;
        }
    }
    while (d > 0U)
        out[i++] = digits[--d];
    out[i] = '\0';
}

static void run_pipeline(Q9SH_State *st, const char *left, const char *right)
{
    char pname[32];
    int32_t p_wr;
    int32_t p_rd;
    int32_t saved_out;
    int32_t saved_in;
    int32_t pid1;
    int32_t pid2;
    int bg_unused = 0;

    parse_simple(left, st->cmd, st->args, 0, 0, &bg_unused);
    parse_simple(right, st->cmd2, st->args2, 0, 0, &bg_unused);
    if (st->cmd[0] == '\0' || st->cmd2[0] == '\0') {
        q9_putln(Q9_PATH_STDERR, "q9sh: invalid pipeline");
        return;
    }

    ++st->pipe_seq;
    build_pipe_name(pname, st->pipe_seq);
    p_wr = q9_open(pname, Q9_WRITE);
    if (p_wr < 0) {
        q9_puts(Q9_PATH_STDERR, "q9sh: cannot open pipe (error ");
        q9_putu32(Q9_PATH_STDERR, (uint32_t)(-p_wr));
        q9_putln(Q9_PATH_STDERR, ")");
        return;
    }
    p_rd = q9_open(pname, Q9_READ);
    if (p_rd < 0) {
        (void)q9_close((uint32_t)p_wr);
        q9_puts(Q9_PATH_STDERR, "q9sh: cannot open pipe read end (error ");
        q9_putu32(Q9_PATH_STDERR, (uint32_t)(-p_rd));
        q9_putln(Q9_PATH_STDERR, ")");
        return;
    }

    saved_out = redirect_fd(Q9_PATH_STDOUT, (uint32_t)p_wr);
    pid1 = fork_with_load(st->cmd, st->args);
    restore_path(Q9_PATH_STDOUT, saved_out);
    (void)q9_close((uint32_t)p_wr);

    saved_in = redirect_fd(Q9_PATH_STDIN, (uint32_t)p_rd);
    pid2 = fork_with_load(st->cmd2, st->args2);
    restore_path(Q9_PATH_STDIN, saved_in);
    (void)q9_close((uint32_t)p_rd);

    if (pid1 > 0 || pid2 > 0) {
        int left_open = (pid1 > 0) ? 1 : 0;
        int right_open = (pid2 > 0) ? 1 : 0;
        while (left_open || right_open) {
            uint32_t status = 0U;
            int32_t got = q9_wait(&status);
            if (got < 0)
                break;
            if (got == pid1)
                left_open = 0;
            if (got == pid2) {
                right_open = 0;
                st->last_status = status;
            }
        }
    }
}

static void run_command(Q9SH_State *st, int bg)
{
    int32_t saved_in = -1;
    int32_t saved_out = -1;

    if (st->redir_in[0] != '\0') {
        saved_in = redirect_open(Q9_PATH_STDIN, st->redir_in, Q9_READ, 0);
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
        saved_out = redirect_open(Q9_PATH_STDOUT, st->redir_out, Q9_WRITE, 1);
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
        q9_putln(Q9_PATH_STDOUT,
                 "Q9-OS/" Q9_PLATFORM_NAME " q9sh built-ins: help ver chd chx set unset env wait kill exit");
        q9_putln(Q9_PATH_STDOUT,
                 "External modules: echo mdir mfree procs dir list copy del makdir");
    } else if (q9_strieq(st->cmd, "ver")) {
        q9_putln(Q9_PATH_STDOUT, "Q9-OS/" Q9_PLATFORM_NAME " pure Q9 system (q9sh 0.11)");
    } else if (q9_strieq(st->cmd, "chd") || q9_strieq(st->cmd, "chx")) {
        uint16_t mode = q9_strieq(st->cmd, "chx")
            ? (uint16_t)(Q9_DIR | Q9_EXEC) : (uint16_t)(Q9_DIR | Q9_UPDATE);
        if (st->args[0] == '\0') {
            q9_putln(Q9_PATH_STDERR, "usage: chd DIR");
        } else {
            int32_t rc = q9_chgdir(st->args, mode);
            if (rc < 0) {
                q9_puts(Q9_PATH_STDERR, st->cmd);
                q9_puts(Q9_PATH_STDERR, ": error ");
                q9_putu32(Q9_PATH_STDERR, (uint32_t)(-rc));
                q9_putln(Q9_PATH_STDERR, "");
                st->last_status = (uint32_t)(-rc);
            }
        }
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
        int32_t pid = fork_with_load(st->cmd, st->args);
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

static void exec_line(Q9SH_State *st)
{
    char *bar = 0;
    uint32_t i;

    for (i = 0U; st->line[i] != '\0' && st->line[i] != '#' && st->line[i] != '*'; ++i) {
        if (st->line[i] == '|') {
            bar = &st->line[i];
            break;
        }
    }
    if (bar != 0) {
        *bar = '\0';
        run_pipeline(st, st->line, bar + 1);
    } else {
        int bg = 0;
        parse_simple(st->line, st->cmd, st->args, st->redir_in, st->redir_out, &bg);
        if (st->cmd[0] != '\0')
            run_command(st, bg);
    }
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    Q9SH_State *st = (Q9SH_State *)state;
    char script[PATH_MAX_LEN];
    uint32_t in_path = Q9_PATH_STDIN;
    int interactive = 1;

    memset(st, 0, sizeof(*st));
    env_set(st, "SHELL=q9sh");
    env_set(st, "TERM=/term");

    script[0] = '\0';
    if (fp != 0 && fp->params != 0 && fp->param_size > 0U) {
        uint32_t i = 0U;
        uint32_t n = 0U;
        while (i < fp->param_size && is_space(fp->params[i]))
            ++i;
        while (i < fp->param_size && fp->params[i] != '\0' && !is_space(fp->params[i]) &&
               n + 1U < sizeof(script))
            script[n++] = fp->params[i++];
        script[n] = '\0';
    }

    if (script[0] != '\0') {
        int32_t p = q9_open(script, Q9_READ);
        if (p < 0) {
            q9_puts(Q9_PATH_STDERR, "q9sh: cannot open ");
            q9_puts(Q9_PATH_STDERR, script);
            q9_puts(Q9_PATH_STDERR, " (error ");
            q9_putu32(Q9_PATH_STDERR, (uint32_t)(-p));
            q9_putln(Q9_PATH_STDERR, ")");
            return 1;
        }
        in_path = (uint32_t)p;
        interactive = 0;
    }

    if (interactive)
        q9_putln(Q9_PATH_STDOUT, "Q9-OS/" Q9_PLATFORM_NAME " q9sh ready (type 'help' or 'exit')");
    while (!st->quit) {
        int32_t n;

        if (interactive)
            q9_puts(Q9_PATH_STDOUT, "q9$ ");
        n = q9_readln(in_path, st->line, LINE_MAX - 1U);
        if (n < 0) {
            if (-n == (int32_t)Q9_ERR_EOF)
                break;
            continue;
        }
        if (n == 0)
            break;
        st->line[(uint32_t)n] = '\0';
        exec_line(st);
    }
    if (!interactive)
        (void)q9_close(in_path);
    return (int32_t)st->last_status;
}

#pragma GCC visibility pop
