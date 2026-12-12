//-------------------------------------------------------------------------------------------------
// File:         sysgo.c
//
// Description:  First user-state process (module "sysgo"): announces
//               system startup on the inherited console paths (0, 1, 2) and forks "q9sh". If
//               invoked with parameter "once" (used by automated QEMU smoke tests), sysgo exits
//               cleanly after q9sh ends; otherwise it restarts q9sh in a loop.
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
// 26-12-07| 0.11| Set default data (/dd) and execution (/dd/CMDS) directories if present   | gud
// 26-12-07| 0.12| Execute /dd/SYS/startup via q9sh before interactive shell (step 3)       | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rt.h"

#ifndef Q9_SYSTEM_BANNER
#define Q9_SYSTEM_BANNER ""
#endif

#ifndef Q9_STARTUP_PATH
#define Q9_STARTUP_PATH "/dd/SYS/startup"
#endif

#define RETRY_TICKS     50U

#pragma GCC visibility push(hidden)

static int32_t sysgo_run(int run_once)
{
    if (Q9_SYSTEM_BANNER[0] != '\0')
        q9_putln(Q9_PATH_STDOUT, Q9_SYSTEM_BANNER);
    /* I$ChgDir selects data or execution context from the access mode. The
       directory attribute belongs to I$Open, not this service. */
    (void)q9_chgdir("/dd", Q9_UPDATE);
    (void)q9_chgdir("/dd/CMDS", Q9_EXEC);

    // Run the configured startup procedure before opening the interactive shell.
    {
        const char *script = Q9_STARTUP_PATH;
        int32_t sp = q9_open(script, Q9_READ);
        if (sp >= 0) {
            int32_t spid;
            (void)q9_close((uint32_t)sp);
            spid = q9_fork_load("q9sh", script, q9_strlen(script) + 1U, 3U);
            if (spid > 0) {
                for (;;) {
                    uint32_t st = 0U;
                    int32_t got = q9_wait(&st);
                    if (got == spid || got < 0)
                        break;
                }
            }
        }
    }
    for (;;) {
        int32_t pid = q9_fork_load("q9sh", "", 1U, 3U);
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

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    int run_once = fp != 0 && fp->params != 0 && fp->param_size >= 4U &&
                   fp->params[0] == 'o' && fp->params[1] == 'n' &&
                   fp->params[2] == 'c' && fp->params[3] == 'e';
    (void)state;
    return sysgo_run(run_once);
}

int32_t q9sysgo_native(const char *params, uint32_t size)
{
    int run_once = params != 0 && size >= 4U && params[0] == 'o' &&
                   params[1] == 'n' && params[2] == 'c' && params[3] == 'e';
    return sysgo_run(run_once);
}

#pragma GCC visibility pop
