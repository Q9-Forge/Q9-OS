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

#if defined(Q9_DEFAULT_DISK) || defined(Q9_SATA_ROOT) || defined(Q9_WINDOW_CONSOLE)
#include "q9iosvc_32.h"
#include "q9boot_devices.h"
#include "q9endian.h"
static unsigned alias(const char *from,const char *to)
{
    uint8_t block[Q9_IO_ALIAS_SIZE]={0};
    q9_putle16(block,Q9_PB_CODE,Q9_IO_ALIAS);
    q9_putle16(block,Q9_PB_EDITION,1);
    q9_putle32(block,Q9_PB_PARAM_SIZE,sizeof(block));
    q9_putle32(block,Q9_IO_ALIAS_ALIAS_NAME,(uintptr_t)from);
    q9_putle32(block,Q9_IO_ALIAS_REAL_NAME,(uintptr_t)to);
    return q9rt_syscall(block);
}
#endif
#ifdef Q9_SATA_ROOT
#ifndef Q9_RECOVERY_ONLY
static int available(const char *name, const char *expected)
{
    char data[16];
    unsigned len = expected ? q9_strlen(expected) : 1;
    int fd = q9_open(name, Q9_READ);
    if (fd < 0) return 0;
    int n = q9_read(fd, data, expected ? sizeof(data) : 1);
    q9_close(fd);
    if (n != (int)len) return 0;
    if (expected)
        for (unsigned i = 0; i < len; ++i)
            if (data[i] != expected[i]) return 0;
    return 1;
}

#endif
/* Use the recovery volume unless a complete installation can start a shell. */
static unsigned choose_root(void)
{
#ifndef Q9_RECOVERY_ONLY
    if (available(Q9_SATA_VOLUME "/SYS/q9ready", "Q9ROOT1\r") &&
        available(Q9_SATA_VOLUME "/startup", 0) && available(Q9_SATA_VOLUME "/CMDS/ddsync", 0) &&
        !alias("/dd", Q9_SATA_VOLUME)) {
        if (!q9_chgdir("/dd", Q9_UPDATE) && !q9_chgdir("/dd/CMDS", Q9_EXEC) &&
            !q9_load("q9sh", Q9_READ | Q9_EXEC)) {
            q9_putln(1, "System disk /dd on SATA (" Q9_SATA_VOLUME ")");
            return 0;
        }
    }
#endif
    unsigned error=alias("/dd", Q9_RECOVERY_VOLUME);
    if (!error) q9_putln(1, "System disk /dd on USB recovery RAM disk");
    return error;
}
#endif

static int32_t sysgo_run(int run_once)
{
    if (Q9_SYSTEM_BANNER[0] != '\0')
        q9_putln(Q9_PATH_STDOUT, Q9_SYSTEM_BANNER);
#if defined(Q9_WINDOW_CONSOLE) || defined(Q9_SATA_ROOT)
    alias("/w1", "/term");
#endif
#ifdef Q9_SATA_ROOT
    if (choose_root()) return 1;
#elif defined(Q9_DEFAULT_DISK)
    if (alias("/dd", Q9_DEFAULT_DISK)) return 1;
#endif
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

static int run_once_requested(const char *params, uint32_t size)
{
    return params != 0 && size >= 4U && params[0] == 'o' &&
           params[1] == 'n' && params[2] == 'c' && params[3] == 'e';
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    (void)state;
    return sysgo_run(fp != 0 && run_once_requested(fp->params, fp->param_size));
}

#if UINTPTR_MAX > 0xFFFFFFFFu
int32_t q9_main_native(const char *params, uint32_t size)
{
    return sysgo_run(run_once_requested(params, size));
}
#endif

#pragma GCC visibility pop
