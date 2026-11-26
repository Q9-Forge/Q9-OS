//-------------------------------------------------------------------------------------------------
// File:         sysgo.c
//
// Description:  sysgo, the first program after the boot: sets the default directories, runs
//               /dd/SYS/startup through a shell and then keeps an interactive shell on the
//               console.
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
// bash is the standard shell; it gets the argument list form (lib/q9param.c), its command line
// form does not work. Without bash, q9sh runs the startup file as its standard input. A startup
// file that does not begin with "#" is a procedure file and runs through q9sh even when bash is
// there. Shell modules are loaded from the execution directory if they are not in memory.
// Paths 0, 1 and 2 are the console opened by the I/O manager at boot.

#include "../lib/q9os.h"

#define BASH            "bash"
#define Q9SH            "q9sh"
#define STARTUP         "/dd/SYS/startup"
#define PAR_MAX         512         // size of the parameter block
#define ENV_COUNT       4           // environment strings
#define MSG_MAX         80          // message buffer
#define MSG_TEXT        78          // longest message text (room for the line end)
#define CHAR_CR         13          // line end
#define PATH_ERR        2           // error path
#define FORK_PATHS      3           // standard paths passed to a child
#define RETRY_TICKS     100         // pause before the shell is forked again
#define MOD_ANY         0           // Q$Link: any module type

static char g_par[PAR_MAX];             // parameter block for the shell
static char *g_env[ENV_COUNT];          // environment, set in main

//-------------------------------------------------------------------------------------------------
// Function:     say
// Description:  Writes a zero-terminated message and a line end to the error path.
// Parameter:    char *msg                        message
// Return:       -
//-------------------------------------------------------------------------------------------------
static void say(char *msg)
{
    char buf[MSG_MAX];
    long n;

    n = 0;
    while (msg[n] != 0 && n < MSG_TEXT) {
        buf[n] = msg[n];
        n = n + 1;
    }
    buf[n] = CHAR_CR;
    q9_writln(PATH_ERR, buf, n + 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     have
// Description:  Makes sure a module is in memory: loads it once from the execution directory;
//               the link of the load is kept for later forks.
// Parameter:    char *name                       module name
// Return:       long                             1 if the module is available, 0 if not
//-------------------------------------------------------------------------------------------------
static long have(char *name)
{
    long mod;

    mod = q9_link(name, MOD_ANY);
    if (mod >= 0) {
        q9_unlink(mod);
        return 1;
    }
    return q9_load(name, Q9_EXEC) >= 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     run
// Description:  Forks a program and waits for it.
// Parameter:    char *name                       module
//               char *params                     parameter block
//               long size                        size of the parameter block
// Return:       long                             0, or the error of the fork
//-------------------------------------------------------------------------------------------------
static long run(char *name, char *params, long size)
{
    long pid;
    long status;

    pid = q9_fork(name, params, size, FORK_PATHS);
    if (pid < 0) {
        return pid;
    }
    while (q9_wait(&status) != pid) {
        // another child ended
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     run_shell
// Description:  Starts a shell with argument list and environment.
// Parameter:    char *name                       bash or q9sh
//               char *args                       arguments (0: none)
// Return:       long                             0, or an error
//-------------------------------------------------------------------------------------------------
static long run_shell(char *name, char *args)
{
    long n;

    g_env[2] = (name[0] == 'b') ? "SHELL=bash" : "SHELL=q9sh";
    n = q9_mkparam(g_par, PAR_MAX, name, args, g_env, ENV_COUNT);
    if (n < 0) {
        return -1;
    }
    return run(name, g_par, n);
}

//-------------------------------------------------------------------------------------------------
// Function:     startup_q9sh
// Description:  Runs the startup file as standard input of q9sh.
// Parameter:    -
// Return:       -
//-------------------------------------------------------------------------------------------------
static void startup_q9sh(void)
{
    long save;
    long path;

    save = q9_dup(0);
    q9_close(0);
    path = q9_open(STARTUP, Q9_READ);
    if (path == 0) {
        if (run_shell(Q9SH, 0) < 0) {
            say("sysgo: can't run the shell for SYS/startup");
        }
        q9_close(0);
    } else if (path > 0) {
        q9_close(path);
    }
    q9_dup(save);
    q9_close(save);
}

//-------------------------------------------------------------------------------------------------
// Function:     bash_syntax
// Description:  Tells whether the startup file begins with "#" (bash syntax).
// Parameter:    -
// Return:       long                             1 bash syntax, 0 procedure file, -1 no file
//-------------------------------------------------------------------------------------------------
static long bash_syntax(void)
{
    char c[1];
    long path;
    long n;

    path = q9_open(STARTUP, Q9_READ);
    if (path < 0) {
        return -1;
    }
    c[0] = 0;
    n = q9_read(path, c, 1);
    q9_close(path);
    return (n == 1 && c[0] == '#') ? 1 : 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Directories, startup file, then a console shell that is restarted forever.
// Parameter:    int argc                         not used
//               char **argv                      not used
// Return:       int                              does not return
//-------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
    long bash;
    long path;
    long err;

    (void)argc;
    (void)argv;
    g_env[0] = "HOME=/dd";
    g_env[1] = "USER=super";
    g_env[2] = "SHELL=bash";
    g_env[3] = "PATH=/dd/CMDS";
    if (q9_chgdir("/dd/CMDS", Q9_EXEC) < 0) {
        say("sysgo: can't chx to /dd/CMDS");
    }
    if (q9_chgdir("/dd", Q9_UPDATE) < 0) {
        say("sysgo: can't chd to /dd");
    }

    bash = have(BASH);
    if (!have(Q9SH) && !bash) {
        say("sysgo: no shell (bash, q9sh)");
    }

    // startup file: bash syntax through bash, procedure file through q9sh
    path = bash_syntax();
    if (path == 1 && bash) {
        if (run_shell(BASH, STARTUP) < 0) {
            say("sysgo: can't run bash for SYS/startup");
        }
    } else if (path >= 0) {
        startup_q9sh();
    }

    // console shell, restarted when it ends
    for (;;) {
        err = run_shell(bash ? BASH : Q9SH, 0);
        if (err < 0) {
            say("sysgo: can't fork the shell");
            q9_sleep(RETRY_TICKS);
        }
    }
    return 0;
}
