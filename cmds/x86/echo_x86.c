//-------------------------------------------------------------------------------------------------
// File:         echo_x86.c
//
// Description:  Standalone Q9/x86 "echo" command: prints its parameter string to stdout.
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

#pragma GCC visibility push(hidden)

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    uint32_t len = 0U;
    char cr = '\r';

    (void)state;
    if (fp != 0 && fp->params != 0 && fp->param_size > 0U) {
        while (len < fp->param_size && fp->params[len] != '\0' &&
               fp->params[len] != '\r' && fp->params[len] != '\n')
            ++len;
        if (len > 0U)
            (void)q9_write(Q9_PATH_STDOUT, fp->params, len);
    }
    (void)q9_writln(Q9_PATH_STDOUT, &cr, 1U);
    return 0;
}

#pragma GCC visibility pop
