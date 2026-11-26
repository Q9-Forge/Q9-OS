//-------------------------------------------------------------------------------------------------
// File:         tsmon.c
//
// Description:  Terminal monitor of the Q9-System: keeps a terminal ready for logins. Waits for
//               a key, runs login on that terminal and repeats.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Usage: tsmon [<device>]     e.g. "tsmon /term &" in SYS/startup
//   - With a device, tsmon opens it as paths 0, 1 and 2 (update mode); without one it uses the
//     paths it inherited.
//   - One device per tsmon; several terminals need several tsmon processes.
//   - Ends when the terminal reports end of file (or an error) while it waits for a key.

#include "../lib/q9os.h"

#define LOGIN           "login"     // program started for each login
#define PATH_IN         0           // standard input
#define PATH_ERR        2           // standard error
#define STD_PATHS       3           // standard paths 0, 1 and 2
#define CHAR_CR         13          // line end
#define LINE_MAX        80          // size of the key line buffer
#define RETRY_TICKS     100         // pause after a failed login start

//-------------------------------------------------------------------------------------------------
// Function:     len
// Description:  Length of a zero-terminated string.
// Parameter:    char *s                          string
// Return:       long                             number of characters
//-------------------------------------------------------------------------------------------------
static long len(char *s)
{
    long n;

    n = 0;
    while (s[n] != 0) {
        n = n + 1;
    }
    return n;
}

//-------------------------------------------------------------------------------------------------
// Function:     say
// Description:  Writes a message and a line end to the error path.
// Parameter:    char *s                          message
// Return:       -
//-------------------------------------------------------------------------------------------------
static void say(char *s)
{
    char cr[1];

    q9_write(PATH_ERR, s, len(s));
    cr[0] = CHAR_CR;
    q9_writln(PATH_ERR, cr, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     attach
// Description:  Opens the device and makes it paths 0, 1 and 2.
// Parameter:    char *dev                        device name
// Return:       long                             0, or -(error number)
//-------------------------------------------------------------------------------------------------
static long attach(char *dev)
{
    long path;
    long i;

    path = q9_open(dev, Q9_UPDATE);
    if (path < 0) {
        return path;
    }
    for (i = 0; i < STD_PATHS; i = i + 1) {
        q9_close(i);
        q9_dup(path);           // Q$Dup returns the lowest free number
    }
    q9_close(path);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     run_login
// Description:  Starts login on the current paths and waits for it; loads it first if it is not
//               in memory.
// Parameter:    -
// Return:       long                             0, or the error of the start
//-------------------------------------------------------------------------------------------------
static long run_login(void)
{
    char par[1];
    long pid;
    long mod;
    long status;

    par[0] = CHAR_CR;
    pid = q9_fork(LOGIN, par, 1, STD_PATHS);
    if (pid == -Q9_ERR_MNF) {
        mod = q9_load(LOGIN, Q9_EXEC);
        if (mod < 0) {
            return mod;
        }
        pid = q9_fork(LOGIN, par, 1, STD_PATHS);
        q9_unlink(mod);
    }
    if (pid < 0) {
        return pid;
    }
    status = 0;
    q9_wait(&status);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Attaches the terminal, then repeats: wait for a key, run login.
// Parameter:    int argc                         number of arguments
//               char **argv                      arguments; argv[1] = device (optional)
// Return:       int                              0 at end of file, 1 if the device fails
//-------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
    char line[LINE_MAX];
    long e;

    if (argc > 1) {
        e = attach(argv[1]);
        if (e < 0) {
            say("tsmon: can't open the terminal");
            return 1;
        }
    }
    for (;;) {
        if (q9_readln(PATH_IN, line, LINE_MAX) <= 0) {
            return 0;
        }
        e = run_login();
        if (e < 0) {
            say("tsmon: can't start login");
            q9_sleep(RETRY_TICKS);
        }
    }
    return 0;
}
