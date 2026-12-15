//-------------------------------------------------------------------------------------------------
// File:         q9kbd.c
//
// Description:  Keyboard reader of the window file manager q9wm: attaches a keyboard device to
//               a graphics device (QSS_SetKey) and lends its process to the keyboard input
//               (QSS_KbdRun) until the keyboard is detached or a signal arrives.
//               Usage: q9kbd <device> <keyboard> [-s=<switch character>] [-f=<focus mode>]
//                 device     graphics device, e.g. /g
//                 keyboard   keyboard device, e.g. /term
//                 -s=<n>     focus switch character (decimal or 0x hex); without it the focus
//                            is fixed on
//                 -f=<n>     focus mode: < 0 fixed on, 0 off, > 0 on (default: on with -s)
//               docs/spec.md, section 10.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-15| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <modes.h>

#define SS_SETKEY           0x10A       // attach a keyboard device
#define SS_KBDRUN           0x225       // run the keyboard input
#define FOCUS_FIXED         -1          // focus mode: always on
#define FOCUS_ON            1           // focus mode: switch character toggles, on
#define R_D0                0           // register block of q9wm_calls.a
#define R_D1                1
#define R_D2                2
#define R_D3                3
#define R_A0                4
#define R_REGS              5
#define OPT_PREFIX_LEN      3           // "-s=" and "-f="
#define EXIT_USAGE          1

// q9wm_calls.a
int32_t wm_setstt(uint32_t *r);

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
// Function:     main
// Description:  Parse the arguments, attach the keyboard, run the keyboard input.
// Parameter:    int argc                         argument count
//               char **argv                      arguments
// Return:       int                              0, or the error or signal that ended it
//-------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
    char *dev;
    char *kbd;
    int32_t sw;
    int32_t mode;
    int32_t have_mode;
    int32_t e;
    int i;
    path_id path;
    uint32_t r[R_REGS];

    dev = 0;
    kbd = 0;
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
        } else if (kbd == 0) {
            kbd = argv[i];
        } else {
            usage();
        }
    }
    if (dev == 0 || kbd == 0) {
        usage();
    }

    e = _os_open(dev, S_IREAD | S_IWRITE, &path);
    if (e != 0) {
        printf("q9kbd: cannot open %s: error %d\n", dev, (int)e);
        return (int)e;
    }
    r[R_D0] = (uint32_t)path;
    r[R_D1] = SS_SETKEY;
    r[R_D2] = (uint32_t)sw;
    r[R_D3] = (uint32_t)mode;
    r[R_A0] = (uint32_t)kbd;
    e = wm_setstt(r);
    if (e != 0) {
        printf("q9kbd: cannot attach %s: error %d\n", kbd, (int)e);
        return (int)e;
    }
    r[R_D0] = (uint32_t)path;
    r[R_D1] = SS_KBDRUN;
    r[R_D2] = 0;
    r[R_D3] = 0;
    r[R_A0] = 0;
    e = wm_setstt(r);
    _os_close(path);
    return (int)e;
}
