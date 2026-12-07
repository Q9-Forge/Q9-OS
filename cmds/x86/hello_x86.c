//-------------------------------------------------------------------------------------------------
// File:         hello_x86.c
//
// Description:  Small standalone Q9/x86 disk-resident command (/dd/CMDS/hello): verifies dynamic
//               Q$Load from the RBF IDE disk and execution through q9sh.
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
    (void)state;
    (void)fp;
    q9_putln(Q9_PATH_STDOUT, "hello from /dd/CMDS/hello (loaded from RBF disk)");
    return 0;
}

#pragma GCC visibility pop
