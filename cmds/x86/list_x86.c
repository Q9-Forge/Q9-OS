//-------------------------------------------------------------------------------------------------
// File:         list_x86.c
//
// Description:  Standalone Q9/x86 "list" command: copies a file (or stdin if no argument is
//               given, e.g. as pipe consumer) to stdout, converting CR/LF line endings cleanly.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 2)                           | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rt_x86.h"

#pragma GCC visibility push(hidden)

static void trim_arg(const Q9X_ForkParam *fp, char *out, uint32_t max)
{
    uint32_t i = 0U;
    uint32_t n = 0U;

    out[0] = '\0';
    if (fp == 0 || fp->params == 0 || fp->param_size == 0U)
        return;
    while (i < fp->param_size && (fp->params[i] == ' ' || fp->params[i] == '\t'))
        ++i;
    while (i < fp->param_size && fp->params[i] != '\0' && fp->params[i] != '\r' &&
           fp->params[i] != '\n' && fp->params[i] != ' ' && fp->params[i] != '\t' &&
           n + 1U < max) {
        out[n++] = fp->params[i++];
    }
    out[n] = '\0';
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    char target[64];
    uint8_t buf[256];
    uint32_t in_path = Q9_PATH_STDIN;
    int opened = 0;
    int32_t n;

    (void)state;
    trim_arg(fp, target, sizeof(target));
    if (target[0] != '\0') {
        int32_t p = q9_open(target, Q9_READ);
        if (p < 0) {
            q9_puts(Q9_PATH_STDERR, "list: cannot open ");
            q9_puts(Q9_PATH_STDERR, target);
            q9_puts(Q9_PATH_STDERR, " (error ");
            q9_putu32(Q9_PATH_STDERR, (uint32_t)(-p));
            q9_putln(Q9_PATH_STDERR, ")");
            return 1;
        }
        in_path = (uint32_t)p;
        opened = 1;
    }

    while ((n = q9_read(in_path, buf, sizeof(buf))) > 0) {
        int32_t i;
        for (i = 0; i < n; ++i) {
            uint8_t c = buf[i];
            if (c == '\r' || c == '\n') {
                char cr = '\r';
                (void)q9_writln(Q9_PATH_STDOUT, &cr, 1U);
            } else {
                (void)q9_write(Q9_PATH_STDOUT, &c, 1U);
            }
        }
    }

    if (opened)
        (void)q9_close(in_path);
    return 0;
}

#pragma GCC visibility pop
