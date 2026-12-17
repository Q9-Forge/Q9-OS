//-------------------------------------------------------------------------------------------------
// File:         q9kbd.c
//
// Description:  Keyboard reader of the window file manager q9wm. In user state it opens the
//               keyboard device, clears its path options (every key arrives unchanged), hands
//               the path to the graphics device (QSS_KbdPath) and passes every key on with
//               QSS_KeyIn. It reads only when SS_Ready says a key waits and otherwise sleeps
//               until SS_SSig signals one: a waiting read would hold the device and block its
//               output. It ends when the keyboard is detached (QSS_KeyIn answers QErr$EOF, or
//               QSS_SetKey 0 sends QS$Abort) or a call fails. q9wm itself opens no device: a
//               nested Q$Open inside a manager call overruns the system stack.
//               Usage: q9kbd <device> <keyboard> [-s=<switch character>] [-f=<focus mode>]
//                 device     graphics device, e.g. /g
//                 keyboard   keyboard device, e.g. /term
//                 -s=<n>     focus switch character (decimal or 0x hex); without it the focus
//                            is fixed on
//                 -f=<n>     focus mode: < 0 fixed on, 0 off, > 0 on (default: on with -s)
//               docs/spec.md, sections 8.2 and 10.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-15| 0.10| Initial version                                                          | cla
// 26-12-17| 0.11| Opens and reads the keyboard itself: QSS_KbdPath, QSS_KeyIn              | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <modes.h>
#include <signal.h>

#define SS_OPT              0x00        // path options
#define SS_READY            0x01        // input ready
#define SS_SSIG             0x1A        // signal on input
#define SS_RELEA            0x1B        // release SS_SSIG
#define SS_KBDPATH          0x226       // hand the keyboard path to q9wm
#define SS_KEYIN            0x227       // one key to q9wm
#define FOCUS_FIXED         -1          // focus mode: always on
#define FOCUS_ON            1           // focus mode: switch character toggles, on
#define R_D0                0           // register block of q9wm_calls.a
#define R_D1                1
#define R_D2                2
#define R_D3                3
#define R_A0                4
#define R_REGS              5
#define OPT_BLOCK           128         // option block of a path
#define OPT_UPC             0x01        // options cleared, offsets in the block (spec 8.2)
#define OPT_EKO             0x04
#define OPT_ALF             0x05
#define OPT_NUL             0x06
#define OPT_PAU             0x07
#define OPT_PSC             0x0F
#define OPT_INT             0x10
#define OPT_QUT             0x11
#define OPT_XON             0x18
#define OPT_XOFF            0x19
#define OPT_PREFIX_LEN      3           // "-s=" and "-f="
#define EXIT_USAGE          1
#define Q9_ERR_EOF          0xD3        // QSS_KeyIn: keyboard detached
#define Q9_ERR_NOTRDY       0xF6        // SS_Ready: no key waits
#define SIG_KEY             0x40        // signal of SS_SSig: a key waits
#define WAIT_TICKS          25          // longest sleep without a signal

// q9wm_calls.a
int32_t wm_getstt(uint32_t *r);
int32_t wm_setstt(uint32_t *r);

static uint8_t g_opt[OPT_BLOCK];
static volatile int32_t g_key_sig;

//-------------------------------------------------------------------------------------------------
// Function:     on_key
// Description:  Signal handler of SIG_KEY: note that a key waits.
// Parameter:    int sig                          signal
// Return:       -
//-------------------------------------------------------------------------------------------------
static void on_key(int sig)
{
    g_key_sig = sig;
}

//-------------------------------------------------------------------------------------------------
// Function:     path_stat
// Description:  GetStat or SetStat on the keyboard path with D2.
// Parameter:    path_id p                        path
//               uint32_t code                    status code
//               uint32_t d2                      D2
//               int set                          1 = SetStat, 0 = GetStat
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
static int32_t path_stat(path_id p, uint32_t code, uint32_t d2, int set)
{
    uint32_t r[R_REGS];

    r[R_D0] = (uint32_t)p;
    r[R_D1] = code;
    r[R_D2] = d2;
    r[R_D3] = 0;
    r[R_A0] = 0;
    if (set) {
        return wm_setstt(r);
    }
    return wm_getstt(r);
}

//-------------------------------------------------------------------------------------------------
// Function:     next_key
// Description:  Wait for the next key without holding the keyboard device: SS_Ready, else
//               SS_SSig and sleep until the signal (or WAIT_TICKS), then read one byte.
// Parameter:    path_id kbd                      keyboard path
//               uint8_t *key                     receives the key
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
static int32_t next_key(path_id kbd, uint8_t *key)
{
    uint32_t n;
    uint32_t ticks;
    int32_t e;

    for (;;) {
        e = path_stat(kbd, SS_READY, 0, 0);
        if (e == 0) {
            n = 1;
            e = _os_read(kbd, key, &n);
            if (e != 0 || n == 1) {
                return e;
            }
            continue;
        }
        if (e != Q9_ERR_NOTRDY) {
            return e;
        }
        g_key_sig = 0;
        signal(SIG_KEY, (int)on_key);
        e = path_stat(kbd, SS_SSIG, SIG_KEY, 1);
        if (e != 0) {
            return e;
        }
        if (g_key_sig == 0) {
            ticks = WAIT_TICKS;
            _os9_sleep(&ticks);
        }
        path_stat(kbd, SS_RELEA, 0, 1);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     usage
// Description:  Print the usage and end.
// Parameter:    -
// Return:       -
//-------------------------------------------------------------------------------------------------
static void usage(void)
{
    printf("Usage: q9kbd <device> <keyboard> [-s=<switch character>] [-f=<focus mode>]\n");
    printf("  Attaches the keyboard to the graphics device and reads its keys.\n");
    exit(EXIT_USAGE);
}

//-------------------------------------------------------------------------------------------------
// Function:     raw_options
// Description:  Clear echo, upper case, auto line feed, nulls, page pause and the pause,
//               interrupt, quit, X-ON and X-OFF characters of the keyboard path, so that every
//               key arrives unchanged and q9wm alone acts on them (spec 8.2).
// Parameter:    path_id kbd                      keyboard path
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
static int32_t raw_options(path_id kbd)
{
    uint32_t r[R_REGS];
    int32_t e;

    r[R_D0] = (uint32_t)kbd;
    r[R_D1] = SS_OPT;
    r[R_D2] = 0;
    r[R_D3] = 0;
    r[R_A0] = (uint32_t)g_opt;
    e = wm_getstt(r);
    if (e != 0) {
        return e;
    }
    g_opt[OPT_UPC] = 0;
    g_opt[OPT_EKO] = 0;
    g_opt[OPT_ALF] = 0;
    g_opt[OPT_NUL] = 0;
    g_opt[OPT_PAU] = 0;
    g_opt[OPT_PSC] = 0;
    g_opt[OPT_INT] = 0;
    g_opt[OPT_QUT] = 0;
    g_opt[OPT_XON] = 0;
    g_opt[OPT_XOFF] = 0;
    r[R_D0] = (uint32_t)kbd;
    r[R_D1] = SS_OPT;
    r[R_A0] = (uint32_t)g_opt;
    return wm_setstt(r);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Parse the arguments, open graphics device and keyboard, hand the keyboard path
//               to q9wm, then pass every key on.
// Parameter:    int argc                         argument count
//               char **argv                      arguments
// Return:       int                              0 after detaching, or the error that ended it
//-------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
    char *dev;
    char *name;
    int32_t sw;
    int32_t mode;
    int32_t have_mode;
    int32_t e;
    int i;
    path_id path;
    path_id kbd;
    uint32_t r[R_REGS];
    uint8_t key;

    dev = 0;
    name = 0;
    sw = 0;
    mode = FOCUS_FIXED;
    have_mode = 0;
    for (i = 1; i < argc; i = i + 1) {
        if (argv[i][0] == '-' && argv[i][1] == 's' && argv[i][2] == '=') {
            sw = (int32_t)strtol(argv[i] + OPT_PREFIX_LEN, 0, 0);
            if (have_mode == 0) {
                mode = FOCUS_ON;
            }
        } else if (argv[i][0] == '-' && argv[i][1] == 'f' && argv[i][2] == '=') {
            mode = (int32_t)strtol(argv[i] + OPT_PREFIX_LEN, 0, 0);
            have_mode = 1;
        } else if (argv[i][0] == '-') {
            usage();
        } else if (dev == 0) {
            dev = argv[i];
        } else if (name == 0) {
            name = argv[i];
        } else {
            usage();
        }
    }
    if (dev == 0 || name == 0) {
        usage();
    }
    e = _os_open(dev, S_IREAD | S_IWRITE, &path);
    if (e != 0) {
        printf("q9kbd: cannot open %s: error %d\n", dev, (int)e);
        return (int)e;
    }
    e = _os_open(name, S_IREAD | S_IWRITE, &kbd);
    if (e != 0) {
        printf("q9kbd: cannot open %s: error %d\n", name, (int)e);
        return (int)e;
    }
    e = raw_options(kbd);
    if (e != 0) {
        printf("q9kbd: cannot set the options of %s: error %d\n", name, (int)e);
        return (int)e;
    }
    r[R_D0] = (uint32_t)path;
    r[R_D1] = SS_KBDPATH;
    r[R_D2] = (uint32_t)sw;
    r[R_D3] = (uint32_t)mode;
    r[R_A0] = (uint32_t)kbd;
    e = wm_setstt(r);
    if (e != 0) {
        printf("q9kbd: cannot attach %s: error %d\n", name, (int)e);
        return (int)e;
    }
    for (;;) {
        e = next_key(kbd, &key);
        if (e != 0) {
            break;
        }
        r[R_D0] = (uint32_t)path;
        r[R_D1] = SS_KEYIN;
        r[R_D2] = (uint32_t)key;
        r[R_D3] = 0;
        r[R_A0] = 0;
        e = wm_setstt(r);
        if (e != 0) {
            break;
        }
    }
    if (e == Q9_ERR_EOF) {
        e = 0;
    }
    _os_close(kbd);
    _os_close(path);
    return (int)e;
}
