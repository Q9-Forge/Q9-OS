//-------------------------------------------------------------------------------------------------
// File:         copy_x86.c
//
// Description:  Standalone Q9/x86 "copy" command: copies <src> to <dst> in 512-byte chunks.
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

static int parse_two_args(const Q9X_ForkParam *fp, char *a, char *b, uint32_t max)
{
    uint32_t i = 0U;
    uint32_t na = 0U;
    uint32_t nb = 0U;

    a[0] = '\0';
    b[0] = '\0';
    if (fp == 0 || fp->params == 0 || fp->param_size == 0U)
        return 0;
    while (i < fp->param_size && (fp->params[i] == ' ' || fp->params[i] == '\t'))
        ++i;
    while (i < fp->param_size && fp->params[i] != '\0' && fp->params[i] != '\r' &&
           fp->params[i] != '\n' && fp->params[i] != ' ' && fp->params[i] != '\t' &&
           na + 1U < max)
        a[na++] = fp->params[i++];
    a[na] = '\0';
    while (i < fp->param_size && (fp->params[i] == ' ' || fp->params[i] == '\t'))
        ++i;
    while (i < fp->param_size && fp->params[i] != '\0' && fp->params[i] != '\r' &&
           fp->params[i] != '\n' && fp->params[i] != ' ' && fp->params[i] != '\t' &&
           nb + 1U < max)
        b[nb++] = fp->params[i++];
    b[nb] = '\0';
    return (na > 0U && nb > 0U);
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    char src[64];
    char dst[64];
    uint8_t buf[512];
    int32_t in_p;
    int32_t out_p;
    int32_t n;

    (void)state;
    if (!parse_two_args(fp, src, dst, sizeof(src))) {
        q9_putln(Q9_PATH_STDERR, "usage: copy SRC DST");
        return 1;
    }

    in_p = q9_open(src, Q9_READ);
    if (in_p < 0) {
        q9_puts(Q9_PATH_STDERR, "copy: cannot open ");
        q9_puts(Q9_PATH_STDERR, src);
        q9_puts(Q9_PATH_STDERR, " (error ");
        q9_putu32(Q9_PATH_STDERR, (uint32_t)(-in_p));
        q9_putln(Q9_PATH_STDERR, ")");
        return 1;
    }

    (void)q9_delete(dst, Q9_WRITE);
    out_p = q9_create(dst, Q9_WRITE, 0x3FU);
    if (out_p < 0) {
        out_p = q9_open(dst, Q9_WRITE);
        if (out_p < 0) {
            (void)q9_close((uint32_t)in_p);
            q9_puts(Q9_PATH_STDERR, "copy: cannot create ");
            q9_puts(Q9_PATH_STDERR, dst);
            q9_puts(Q9_PATH_STDERR, " (error ");
            q9_putu32(Q9_PATH_STDERR, (uint32_t)(-out_p));
            q9_putln(Q9_PATH_STDERR, ")");
            return 1;
        }
    }

    while ((n = q9_read((uint32_t)in_p, buf, sizeof(buf))) > 0) {
        if (q9_write((uint32_t)out_p, buf, (uint32_t)n) < 0) {
            (void)q9_close((uint32_t)out_p);
            (void)q9_close((uint32_t)in_p);
            q9_putln(Q9_PATH_STDERR, "copy: write error");
            return 1;
        }
    }

    (void)q9_close((uint32_t)out_p);
    (void)q9_close((uint32_t)in_p);
    return 0;
}

#pragma GCC visibility pop
