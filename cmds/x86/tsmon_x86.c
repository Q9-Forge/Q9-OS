//-------------------------------------------------------------------------------------------------
// File:         tsmon_x86.c
//
// Description:  Standalone Q9/x86 "tsmon" (terminal monitor): waits for a wakeup line on the
//               configured terminal (default current stdin/stdout, or device argument such as
//               /term) and forks "login". Supports "-1" for a single login session.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 3)                           | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rt_x86.h"

#pragma GCC visibility push(hidden)

static int is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    char dev[48];
    char buf[16];
    int once = 0;

    (void)state;
    dev[0] = '\0';
    if (fp != 0 && fp->params != 0 && fp->param_size > 0U) {
        uint32_t i = 0U;
        while (i < fp->param_size && fp->params[i] != '\0') {
            char tok[48];
            uint32_t n = 0U;
            while (i < fp->param_size && is_space(fp->params[i]))
                ++i;
            if (i >= fp->param_size || fp->params[i] == '\0')
                break;
            while (i < fp->param_size && fp->params[i] != '\0' && !is_space(fp->params[i]) &&
                   n + 1U < sizeof(tok))
                tok[n++] = fp->params[i++];
            tok[n] = '\0';
            if (q9_streq(tok, "-1"))
                once = 1;
            else if (tok[0] == '/')
                memcpy(dev, tok, n + 1U);
        }
    }

    if (dev[0] != '\0') {
        int32_t p = q9_open(dev, Q9_UPDATE);
        if (p < 0) {
            q9_puts(Q9_PATH_STDERR, "tsmon: cannot open ");
            q9_putln(Q9_PATH_STDERR, dev);
            return 1;
        }
        (void)q9_close(Q9_PATH_STDIN);
        (void)q9_dup((uint32_t)p);
        (void)q9_close(Q9_PATH_STDOUT);
        (void)q9_dup((uint32_t)p);
        (void)q9_close(Q9_PATH_STDERR);
        (void)q9_dup((uint32_t)p);
        (void)q9_close((uint32_t)p);
    }

    for (;;) {
        int32_t pid;
        q9_putln(Q9_PATH_STDOUT, "Q9-OS/x86 tsmon: press Enter to login");
        if (q9_readln(Q9_PATH_STDIN, buf, sizeof(buf) - 1U) < 0)
            return 0;

        pid = q9_fork("login", "", 1U, 3U);
        if (pid == -(int32_t)Q9_ERR_MNF && q9_load("login", Q9_EXEC | Q9_READ) == 0)
            pid = q9_fork("login", "", 1U, 3U);
        if (pid < 0) {
            q9_puts(Q9_PATH_STDERR, "tsmon: cannot start login (error ");
            q9_putu32(Q9_PATH_STDERR, (uint32_t)(-pid));
            q9_putln(Q9_PATH_STDERR, ")");
            if (once)
                return 1;
            (void)q9_sleep(50U);
            continue;
        }
        for (;;) {
            uint32_t st = 0U;
            int32_t got = q9_wait(&st);
            if (got == pid || got < 0)
                break;
        }
        if (once)
            break;
    }
    return 0;
}

#pragma GCC visibility pop
