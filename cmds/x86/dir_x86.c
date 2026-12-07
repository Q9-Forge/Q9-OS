//-------------------------------------------------------------------------------------------------
// File:         dir_x86.c
//
// Description:  Standalone Q9/x86 "dir" command: opens an RBF directory (argument or ".") and
//               prints all non-empty 32-byte RBF directory entries.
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

#define DIR_ENT_SIZE    32U
#define DIR_NAME_MAX    28U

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
    uint8_t ent[DIR_ENT_SIZE];
    int32_t p;

    (void)state;
    trim_arg(fp, target, sizeof(target));
    if (target[0] == '\0') {
        target[0] = '.';
        target[1] = '\0';
    }

    p = q9_open(target, (uint16_t)(Q9_DIR | Q9_READ));
    if (p < 0) {
        q9_puts(Q9_PATH_STDERR, "dir: cannot open ");
        q9_puts(Q9_PATH_STDERR, target);
        q9_puts(Q9_PATH_STDERR, " (error ");
        q9_putu32(Q9_PATH_STDERR, (uint32_t)(-p));
        q9_putln(Q9_PATH_STDERR, ")");
        return 1;
    }

    q9_puts(Q9_PATH_STDOUT, "Directory of ");
    q9_putln(Q9_PATH_STDOUT, target);
    while (q9_read((uint32_t)p, ent, DIR_ENT_SIZE) == (int32_t)DIR_ENT_SIZE) {
        char name[DIR_NAME_MAX + 1U];
        uint32_t i;

        if (ent[0] == 0U)
            continue;
        for (i = 0U; i < DIR_NAME_MAX; ++i) {
            uint8_t b = ent[i];
            name[i] = (char)(b & 0x7FU);
            if ((b & 0x80U) != 0U) {
                ++i;
                break;
            }
        }
        name[i] = '\0';
        q9_puts(Q9_PATH_STDOUT, "  ");
        q9_putln(Q9_PATH_STDOUT, name);
    }
    (void)q9_close((uint32_t)p);
    return 0;
}

#pragma GCC visibility pop
