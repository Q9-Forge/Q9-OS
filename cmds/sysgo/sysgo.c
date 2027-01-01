//-------------------------------------------------------------------------------------------------
// File:         sysgo.c
//
// Description:  First user-state process (module "sysgo"): opens the
//               configured console, establishes paths 0, 1, 2 and forks "q9sh". If
//               invoked with parameter "once" (used by automated QEMU smoke tests), sysgo exits
//               cleanly after q9sh ends; otherwise it restarts q9sh in a loop.
// Owner:        gud / afoe
// Version:      0.15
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
// 27-01-01| 0.13| 64-bit systems with accounts start tsmon on the console                  | cla
// 27-01-01| 0.14| Pi 400: /dd is the RBF volume /c0 when it holds a complete system        | cla
// 27-01-01| 0.15| Pi 400: /boot names the boot volume                                      | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "../../kernel/core/boot_output.h"
#include "q9rt.h"
#include "../../kernel/core/module_format.h"
#if Q9_BOOT_TIMING || defined(Q9_SYSTEM_VOLUME)
#include <programs/user.h>
#endif
#if Q9_BOOT_TIMING
static uint32_t boot_ticks(void) { return (uint32_t)call(Q9A_TICKS, 0, 0).value; }
static uint32_t sign_on;
#endif
#include "../../include/q9endian.h"
#include "../../include/q9init_fields.h"

#ifndef Q9_STARTUP_PATH
#define Q9_STARTUP_PATH "/dd/startup"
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
#if defined(Q9_SATA_ROOT) || defined(Q9_SYSTEM_VOLUME)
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
#endif
#ifdef Q9_SYSTEM_VOLUME
/* IOMan starts with /dd on the boot volume. Move it to the system volume when
 * that is marked ready and can start a shell. Deleting SYS/q9ready there
 * returns to the boot volume at the next start. The boot files stay visible
 * as /boot in both cases. */
static void choose_system(void)
{
    (void)call(Q9A_ALIAS, (uintptr_t)"/boot", (uintptr_t)Q9_BOOT_VOLUME);
    if (available(Q9_SYSTEM_VOLUME "/SYS/q9ready", "Q9ROOT1\r") &&
        available(Q9_SYSTEM_VOLUME "/startup", 0) && available(Q9_SYSTEM_VOLUME "/CMDS/q9sh", 0))
        (void)call(Q9A_ALIAS, (uintptr_t)"/dd", (uintptr_t)Q9_SYSTEM_VOLUME);
}
#endif
#ifdef Q9_SATA_ROOT
/* Use the recovery volume unless a complete installation can start a shell. */
static unsigned choose_root(void)
{
#ifndef Q9_RECOVERY_ONLY
    if (available(Q9_SATA_VOLUME "/SYS/q9ready", "Q9ROOT1\r") &&
        available(Q9_SATA_VOLUME "/startup", 0) && available(Q9_SATA_VOLUME "/CMDS/ddsync", 0) &&
        !alias("/dd", Q9_SATA_VOLUME)) {
        if (!q9_chgdir("/dd", Q9_UPDATE) && !q9_chgdir("/dd/CMDS", Q9_EXEC) &&
            !q9_load("q9sh", Q9_READ | Q9_EXEC)) {
            if (Q9_BOOT_DEBUG) q9_putln(1, "System disk /dd on SATA (" Q9_SATA_VOLUME ")");
            return 0;
        }
    }
#endif
    unsigned error=alias("/dd", Q9_RECOVERY_VOLUME);
    if (Q9_BOOT_DEBUG && !error) q9_putln(1, "System disk /dd on USB recovery RAM disk");
    return error;
}
#endif

/* A manually invoked sysgo keeps the caller's paths. At cold start the
 * first open owns slot zero. Both duplicates share its SCF options. */
static int console_paths(void)
{
    const void *head = 0;
    if (q9_link("init", 0, &head) < 0) return 1;
    const uint8_t *m = head;
    uint32_t size = q9_getle32(m, 4), record = q9_getle32(m, 0x24);
    int fd = -1;
    if (record < size && size - record >= Q9_INIT_CONSOLE_OFFSET + 4) {
        uint32_t off = q9_getle32(m, record + Q9_INIT_CONSOLE_OFFSET);
        char name[128];
        unsigned n = 0;
        if (off && off < size) {
            while (n < sizeof name && n < size - off && m[off+n]) {
                name[n] = (char)m[off+n];
                ++n;
            }
            if (n && n < sizeof name && n < size - off) {
                name[n] = 0;
                fd = q9_open(name, Q9_UPDATE);
            }
        }
    }
    if (fd == 0 && q9_dup(0) == 1 && q9_dup(0) == 2) {
#if Q9_BOOT_TIMING
        sign_on = boot_ticks();
#endif
        const unsigned fields[] = {Q9_INIT_NAME_OFFSET, Q9_INIT_REVISION_OFFSET};
        for (unsigned i = 0; i < 2; ++i) {
            uint32_t off = q9_getle32(m, record + fields[i]);
            if (!off || off >= size) continue;
            unsigned n = 0;
            while (n < size-off && n < 128 && m[off+n]) ++n;
            if (n && n < 128 && n < size-off) {
                if (i) q9_puts(1, " ");
                q9_write(1, m+off, n);
            }
        }
        q9_putln(1, "");
    } else if (fd == 0) {
        fd = -1;
    }
    (void)q9_unlink(head);
    if (fd < 0) return 1;
    if (fd > 0) { (void)q9_close(fd); return 0; }
    return 0;
}

/* The 64-bit systems ask for a login once /dd/SYS/password exists. The other
 * systems keep their shell, their accounts are used by tsmon from startup. */
static int login_wanted(void)
{
#if UINTPTR_MAX > 0xFFFFFFFFu
    int32_t path = q9_open("/dd/SYS/password", Q9_READ);
    if (path < 0) return 0;
    (void)q9_close((uint32_t)path);
    return 1;
#else
    return 0;
#endif
}

/* The installation includes btserve only when a controller, host stack
 * and protected key provider are available. Keep recovery boots independent
 * of Bluetooth, and let sysgo reap the optional worker with other children. */
static void start_bluetooth(void)
{
    int fd = q9_open("/dd/CMDS/btserve", Q9_READ | Q9_EXEC);
    if (fd < 0) return;
    q9_close(fd);
    if (q9_fork_load("btserve", "", 1U, 3U) < 0)
        q9_putln(Q9_PATH_STDERR, "sysgo: Bluetooth service could not start");
}

static int32_t sysgo_run(int run_once)
{
#if Q9_BOOT_TIMING
    uint32_t entered = boot_ticks();
#endif
    if (console_paths()) return 1;
#ifdef Q9_DISKLESS_DISPLAY
    /* Diskless images lack /dd/startup. Feed its standard GP streams
     * through the initial console before starting the first shell. */
    extern const unsigned char q9_display_start[], q9_display_end[];
    const unsigned char *cursor=q9_display_start;
    while (cursor<q9_display_end) {
        size_t left=(size_t)(q9_display_end-cursor);
        int32_t n=q9_write(1,cursor,left>1024?1024:(uint32_t)left);
        if(n<=0) break;
        cursor+=n;
    }
#endif

#if defined(Q9_WINDOW_CONSOLE) || defined(Q9_SATA_ROOT)
    alias("/w1", "/term");
#endif
#ifdef Q9_SATA_ROOT
    if (choose_root()) return 1;
#elif defined(Q9_DEFAULT_DISK)
    if (alias("/dd", Q9_DEFAULT_DISK)) return 1;
#elif defined(Q9_SYSTEM_VOLUME)
    choose_system();
#endif
    /* I$ChgDir selects data or execution context from the access mode. The
       directory attribute belongs to I$Open, not this service. */
    (void)q9_chgdir("/dd", Q9_UPDATE);
    (void)q9_chgdir("/dd/CMDS", Q9_EXEC);

#if Q9_BOOT_TIMING
    uint32_t dirs = boot_ticks();
#endif
    // Run the configured startup procedure before opening the interactive shell.
    {
        const char *script = Q9_STARTUP_PATH;
        int32_t sp = q9_open(script, Q9_READ);
        if (sp >= 0) {
            /* Feed the procedure to the shell once. Asking another shell
             * to execute its pathname would keep both resident until EOF. */
            int32_t spid = -1;
            uint8_t prefix[4];
            int32_t n = q9_read(sp, prefix, sizeof prefix);
            if (n > 0 && q9_module_revision_valid(prefix, (size_t)n)) {
                /* A startup module must still be executed by pathname. */
                spid = q9_fork_load("q9sh", script, q9_strlen(script) + 1U, 3U);
            } else if (n > 0 && !q9_seek(sp, 0)) {
                int32_t saved = q9_dup(0);
                if (saved >= 0) {
                    if (!q9_close(0)) {
                        if (q9_dup(sp) == 0) {
                            spid = q9_fork_load("q9sh", "", 1U, 3U);
                            (void)q9_close(0);
                        }
                        if (q9_dup(saved) != 0) return 1;
                    }
                    (void)q9_close(saved);
                }
            }
            (void)q9_close(sp);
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
#if Q9_BOOT_TIMING
    /* Defer output until the startup script has opened any debug console. */
    uint32_t finished = boot_ticks();
#ifdef Q9_BOOT_TIMING_T0
    int report = q9_open("/t0", Q9_WRITE);
#else
    int report = 1;
#endif
    if (report >= 0 && sign_on >= entered) {
        q9_puts(report, "Boot ticks: sysgo "); q9_putu32(report, entered);
        q9_puts(report, " banner "); q9_putu32(report, sign_on);
        q9_puts(report, " dirs "); q9_putu32(report, dirs);
        q9_puts(report, " startup "); q9_putu32(report, finished);
        q9_putln(report, "");
    }
    if (report > 2) q9_close(report);
#endif
    if (!run_once) start_bluetooth();
    for (;;) {
        /* The checks run again for every session, so a new password file counts at once. */
        const char *program = !run_once && login_wanted() ? "tsmon" : "q9sh";
        int32_t pid = q9_fork_load(program, "", 1U, 3U);
        if (pid < 0) {
            q9_puts(Q9_PATH_STDERR, "sysgo: cannot start ");
            q9_puts(Q9_PATH_STDERR, program);
            q9_puts(Q9_PATH_STDERR, " - ");
            q9_perr(Q9_PATH_STDERR, (uint32_t)(-pid));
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
