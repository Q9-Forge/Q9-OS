//-------------------------------------------------------------------------------------------------
// File:         makdir_x86.c
//
// Description:  Standalone Q9/x86 "makdir" command: creates a directory via Q$MakDir.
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

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    char target[64];
    uint32_t i = 0U;
    uint32_t n = 0U;
    int32_t rc;

    (void)state;
    target[0] = '\0';
    if (fp != 0 && fp->params != 0 && fp->param_size > 0U) {
        while (i < fp->param_size && (fp->params[i] == ' ' || fp->params[i] == '\t'))
            ++i;
        while (i < fp->param_size && fp->params[i] != '\0' && fp->params[i] != '\r' &&
               fp->params[i] != '\n' && fp->params[i] != ' ' && fp->params[i] != '\t' &&
               n + 1U < sizeof(target))
            target[n++] = fp->params[i++];
        target[n] = '\0';
    }
    if (target[0] == '\0') {
        q9_putln(Q9_PATH_STDERR, "usage: makdir DIR");
        return 1;
    }
    rc = q9_makdir(target, (uint16_t)(Q9_DIR | Q9_WRITE), 0x3FU);
    if (rc < 0) {
        q9_puts(Q9_PATH_STDERR, "makdir: cannot create ");
        q9_puts(Q9_PATH_STDERR, target);
        q9_puts(Q9_PATH_STDERR, " (error ");
        q9_putu32(Q9_PATH_STDERR, (uint32_t)(-rc));
        q9_putln(Q9_PATH_STDERR, ")");
        return 1;
    }
    return 0;
}

#pragma GCC visibility pop
