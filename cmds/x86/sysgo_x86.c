//-------------------------------------------------------------------------------------------------
// File:         sysgo_x86.c
//
// Description:  First user-state process (module "sysgo") for the pure Q9 x86 image: announces
//               system startup on the inherited console paths (0, 1, 2) and forks "q9sh". If
//               invoked with parameter "once" (used by automated QEMU smoke tests), sysgo exits
//               cleanly after q9sh ends; otherwise it restarts q9sh in a loop.
// Owner:        gud / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
// 26-12-07| 0.11| Set default data (/dd) and execution (/dd/CMDS) directories if present   | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rt_x86.h"

#define RETRY_TICKS     50U

#pragma GCC visibility push(hidden)

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    int run_once = 0;

    (void)state;
    if (fp != 0 && fp->params != 0 && fp->param_size >= 4U) {
        if (fp->params[0] == 'o' && fp->params[1] == 'n' &&
            fp->params[2] == 'c' && fp->params[3] == 'e')
            run_once = 1;
    }

    q9_putln(Q9_PATH_STDOUT, "Q9-OS/x86 pure Q9 system starting...");
    (void)q9_chgdir("/dd", (uint16_t)(Q9_DIR | Q9_UPDATE));
    (void)q9_chgdir("/dd/CMDS", (uint16_t)(Q9_DIR | Q9_EXEC));
    for (;;) {
        int32_t pid = q9_fork("q9sh", "", 1U, 3U);
        if (pid < 0) {
            q9_puts(Q9_PATH_STDERR, "sysgo: cannot start q9sh (error ");
            q9_putu32(Q9_PATH_STDERR, (uint32_t)(-pid));
            q9_putln(Q9_PATH_STDERR, ")");
            if (run_once)
                return 1;
            (void)q9_sleep(RETRY_TICKS);
            continue;
        }
        for (;;) {
            uint32_t status = 0U;
            int32_t got = q9_wait(&status);
            if (got == pid || got < 0)
                break;
        }
        if (run_once) {
            q9_putln(Q9_PATH_STDOUT, "sysgo: q9sh exited, shutting down");
            return 0;
        }
        (void)q9_sleep(RETRY_TICKS);
    }
}

#pragma GCC visibility pop
