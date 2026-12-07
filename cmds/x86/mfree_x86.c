//-------------------------------------------------------------------------------------------------
// File:         mfree_x86.c
//
// Description:  Standalone Q9/x86 "mfree" command: queries Q$GBlkMp and prints free/total memory
//               and segment count.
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
    Q9X_MemInfo info;
    int32_t rc;

    (void)state;
    (void)fp;
    rc = q9_gblkmp(&info);
    if (rc < 0) {
        q9_puts(Q9_PATH_STDERR, "mfree: Q$GBlkMp error ");
        q9_putu32(Q9_PATH_STDERR, (uint32_t)(-rc));
        q9_putln(Q9_PATH_STDERR, "");
        return 1;
    }
    q9_puts(Q9_PATH_STDOUT, "total ");
    q9_putu32(Q9_PATH_STDOUT, info.total_bytes / 1024U);
    q9_puts(Q9_PATH_STDOUT, " KiB, free ");
    q9_putu32(Q9_PATH_STDOUT, info.free_bytes / 1024U);
    q9_puts(Q9_PATH_STDOUT, " KiB (");
    q9_putu32(Q9_PATH_STDOUT, info.free_segs);
    q9_putln(Q9_PATH_STDOUT, " free segments)");
    return 0;
}

#pragma GCC visibility pop
