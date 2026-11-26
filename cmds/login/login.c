//-------------------------------------------------------------------------------------------------
// File:         login.c
//
// Description:  Login of the Q9-System: asks for user name and password, checks them against
//               /dd/SYS/password, sets user ID and directories and runs the initial program of
//               the account. Built with -DQ9_SU it is su: a new shell with another user ID.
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
// Usage: login [<name>]
//        su [-p] <name> [,] [<password>]   (asks if no password is given; directories stay)
// Password file, one account per line, fields separated by commas:
//   name,password,group.user,priority,execution dir,data dir,program [params]
//   - an empty name matches every name, an empty password asks for none
//   - "." as execution dir means /dd/CMDS, as data dir the current one
// Notes:
//   - Three tries, then exit status 1. The password is read with echo off (SS_OPT echo flag).
//   - The initial program is started and waited for; login ends with its exit status.
//   - The priority field is read but not applied yet (Q$SPrior).
//   - The program gets argv and an environment (HOME, USER, SHELL, PATH) in the parameter
//     block (lib/q9param.c), as bash 1.12 expects it; other programs still see the plain
//     command line in front.

#include "../lib/q9os.h"

#define LINE_MAX        256         // size of a line and name buffer
#define FIELDS          7           // fields of a password file entry
#define OPT_EKO         4           // echo flag in the SS_OPT block
#define OPT_SIZE        128         // size of the SS_OPT block
#define PAR_MAX         1536        // size of the parameter block for Q$Fork
#define ENV_COUNT       4           // environment entries for the program

// Fields of a password file entry
#define FIELD_NAME      0
#define FIELD_PASS      1
#define FIELD_IDS       2           // group.user
#define FIELD_EXEC      4           // execution directory
#define FIELD_DATA      5           // data directory
#define FIELD_PROG      6           // program and parameters

#define PATH_IN         0           // standard input
#define PATH_OUT        1           // standard output
#define PATH_ERR        2           // standard error
#define STD_PATHS       3           // paths passed to the program
#define CHAR_CR         13          // line end
#define CHAR_LF         10          // line feed
#define DEC_BASE        10          // decimal digits
#define GROUP_FACTOR    65536       // user ID = group * GROUP_FACTOR + user
#define TRIES           3           // login tries

static char g_line[LINE_MAX];
static char g_name[LINE_MAX];
static char g_pass[LINE_MAX];
static char g_opt[OPT_SIZE];
static char *g_field[FIELDS];
static char g_env0[LINE_MAX];          // environment for the program
static char g_env1[LINE_MAX];
static char g_env2[LINE_MAX];
static char g_env3[LINE_MAX];
static char *g_envp[ENV_COUNT];
static char g_par[PAR_MAX];             // its Q$Fork parameter block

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
// Function:     same
// Description:  Compares two zero-terminated strings (case-sensitive).
// Parameter:    char *a, char *b                 strings
// Return:       int                              1 if equal, else 0
//-------------------------------------------------------------------------------------------------
static int same(char *a, char *b)
{
    long i;

    for (i = 0; a[i] != 0 || b[i] != 0; i = i + 1) {
        if (a[i] != b[i]) {
            return 0;
        }
    }
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     put
// Description:  Writes a text without line end to a path.
// Parameter:    long path                        path number
//               char *s                          text
// Return:       -
//-------------------------------------------------------------------------------------------------
static void put(long path, char *s)
{
    q9_write(path, s, len(s));
}

//-------------------------------------------------------------------------------------------------
// Function:     put_line
// Description:  Writes a text and a line end to a path.
// Parameter:    long path                        path number
//               char *s                          text
// Return:       -
//-------------------------------------------------------------------------------------------------
static void put_line(long path, char *s)
{
    char cr[1];

    put(path, s);
    cr[0] = CHAR_CR;
    q9_writln(path, cr, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     read_line
// Description:  Reads one line from a path without its CR/LF.
// Parameter:    long path                        path number
//               char *buf                        buffer
//               long n                           size of the buffer
// Return:       long                             characters read, -1 at end of file or error
//-------------------------------------------------------------------------------------------------
static long read_line(long path, char *buf, long n)
{
    long got;

    got = q9_readln(path, buf, n - 1);
    if (got <= 0) {
        return -1;
    }
    while (got > 0 && (buf[got - 1] == CHAR_CR || buf[got - 1] == CHAR_LF)) {
        got = got - 1;
    }
    buf[got] = 0;
    return got;
}

//-------------------------------------------------------------------------------------------------
// Function:     trim
// Description:  Cuts leading and trailing blanks of a field in place.
// Parameter:    char *s                          field
// Return:       char *                           first non-blank character
//-------------------------------------------------------------------------------------------------
static char *trim(char *s)
{
    long n;

    while (*s == ' ') {
        s = s + 1;
    }
    n = len(s);
    while (n > 0 && s[n - 1] == ' ') {
        n = n - 1;
    }
    s[n] = 0;
    return s;
}

//-------------------------------------------------------------------------------------------------
// Function:     dot
// Description:  Tells whether a field is empty or ".".
// Parameter:    char *s                          field
// Return:       int                              1 if empty or ".", else 0
//-------------------------------------------------------------------------------------------------
static int dot(char *s)
{
    return s[0] == 0 || (s[0] == '.' && s[1] == 0);
}

//-------------------------------------------------------------------------------------------------
// Function:     split
// Description:  Splits a password file line at the first six commas into g_field.
// Parameter:    char *line                       line, changed in place
// Return:       long                             number of fields (FIELDS for a full entry)
//-------------------------------------------------------------------------------------------------
static long split(char *line)
{
    long n;
    long i;

    n = 0;
    g_field[n] = line;
    n = n + 1;
    for (i = 0; line[i] != 0 && n < FIELDS; i = i + 1) {
        if (line[i] == ',') {
            line[i] = 0;
            g_field[n] = line + i + 1;
            n = n + 1;
        }
    }
    for (i = 0; i < n; i = i + 1) {
        g_field[i] = trim(g_field[i]);
    }
    return n;
}

//-------------------------------------------------------------------------------------------------
// Function:     number
// Description:  Reads a decimal number.
// Parameter:    char *s                          text
//               char **end                       receives the pointer behind the digits
// Return:       long                             value
//-------------------------------------------------------------------------------------------------
static long number(char *s, char **end)
{
    long v;
    long d;

    v = 0;
    while (*s >= '0' && *s <= '9') {
        d = *s - '0';
        v = v * DEC_BASE + d;
        s = s + 1;
    }
    *end = s;
    return v;
}

//-------------------------------------------------------------------------------------------------
// Function:     find
// Description:  Looks up an account in /dd/SYS/password.
// Parameter:    char *name                       user name
//               long check                       1: compare the password in g_pass too
// Return:       long                             1 found (fields in g_field), 0 no match,
//                                                -1 no password file
//-------------------------------------------------------------------------------------------------
static long find(char *name, long check)
{
    long path;
    long found;
    char *f;

    path = q9_open("/dd/SYS/password", Q9_READ);
    if (path < 0) {
        return -1;
    }
    found = 0;
    while (found == 0 && read_line(path, g_line, LINE_MAX) >= 0) {
        if (g_line[0] == 0 || g_line[0] == '*') {
            continue;
        }
        if (split(g_line) < FIELDS) {
            continue;
        }
        f = g_field[FIELD_NAME];
        if (f[0] != 0 && same(f, name) == 0) {
            continue;
        }
        if (check != 0 && same(g_field[FIELD_PASS], g_pass) == 0) {
            continue;
        }
        found = 1;
    }
    q9_close(path);
    return found;
}

//-------------------------------------------------------------------------------------------------
// Function:     ask_password
// Description:  Reads the password from the standard input into g_pass with echo switched off.
// Parameter:    -
// Return:       -
//-------------------------------------------------------------------------------------------------
static void ask_password(void)
{
    long echo;

    put(PATH_OUT, "Password: ");
    echo = -1;
    if (q9_getopt(PATH_IN, g_opt) == 0) {
        echo = g_opt[OPT_EKO];
        g_opt[OPT_EKO] = 0;
        q9_setopt(PATH_IN, g_opt);
    }
    if (read_line(PATH_IN, g_pass, LINE_MAX) < 0) {
        g_pass[0] = 0;
    }
    if (echo >= 0) {
        g_opt[OPT_EKO] = (char)echo;
        q9_setopt(PATH_IN, g_opt);
        put_line(PATH_OUT, "");
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     cat2
// Description:  Sets dst to a followed by b, cut to LINE_MAX bytes.
// Parameter:    char *dst                        target (LINE_MAX bytes)
//               char *a, char *b                 parts
// Return:       -
//-------------------------------------------------------------------------------------------------
static void cat2(char *dst, char *a, char *b)
{
    long n;

    n = 0;
    while (*a != 0 && n < LINE_MAX - 1) {
        dst[n] = *a;
        n = n + 1;
        a = a + 1;
    }
    while (*b != 0 && n < LINE_MAX - 1) {
        dst[n] = *b;
        n = n + 1;
        b = b + 1;
    }
    dst[n] = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     run
// Description:  Starts the program of the account (first word of line, the rest are its
//               parameters; empty: q9sh) with argv and environment and waits for it.
//               Environment: HOME (data dir, "." -> /dd), USER, SHELL, PATH (execution dir,
//               "." -> /dd/CMDS).
// Parameter:    char *line                       program field, changed in place
//               char *msg                        message prefix if the start fails
// Return:       long                             exit status of the program, 1 if not started
//-------------------------------------------------------------------------------------------------
static long run(char *line, char *msg)
{
    char *prog;
    char *args;
    char *p;
    long n;
    long pid;
    long status;
    long mod;

    prog = line;
    if (prog[0] == 0) {
        prog = "q9sh";
    }
    n = 0;
    while (prog[n] != 0 && prog[n] != ' ') {
        n = n + 1;
    }
    args = prog + n;
    if (*args == ' ') {
        *args = 0;
        args = args + 1;
    }
    p = g_field[FIELD_DATA];
    if (dot(p)) {
        p = "/dd";
    }
    cat2(g_env0, "HOME=", p);
    cat2(g_env1, "USER=", g_name);
    cat2(g_env2, "SHELL=", prog);
    p = g_field[FIELD_EXEC];
    if (dot(p)) {
        p = "/dd/CMDS";
    }
    cat2(g_env3, "PATH=", p);
    g_envp[0] = g_env0;
    g_envp[1] = g_env1;
    g_envp[2] = g_env2;
    g_envp[3] = g_env3;
    n = q9_mkparam(g_par, PAR_MAX, prog, args, g_envp, ENV_COUNT);
    if (n < 0) {
        put(PATH_ERR, msg);
        put_line(PATH_ERR, prog);
        return 1;
    }
    pid = q9_fork(prog, g_par, n, STD_PATHS);
    if (pid == -Q9_ERR_MNF) {
        mod = q9_load(prog, Q9_EXEC);
        if (mod >= 0) {
            pid = q9_fork(prog, g_par, n, STD_PATHS);
            q9_unlink(mod);
        }
    }
    if (pid < 0) {
        put(PATH_ERR, msg);
        put_line(PATH_ERR, prog);
        return 1;
    }
    status = 0;
    q9_wait(&status);
    return status;
}

//-------------------------------------------------------------------------------------------------
// Function:     start
// Description:  Sets user ID and directories from g_field, then runs the initial program.
// Parameter:    -
// Return:       long                             exit status for login
//-------------------------------------------------------------------------------------------------
static long start(void)
{
    char *p;
    long group;
    long user;

    p = g_field[FIELD_IDS];
    group = number(p, &p);
    user = 0;
    if (*p == '.') {
        user = number(p + 1, &p);
    }
    if (q9_suser(group * GROUP_FACTOR + user) < 0) {
        put_line(PATH_ERR, "login: can't set the user ID");
        return 1;
    }
    p = g_field[FIELD_EXEC];
    if (dot(p)) {
        q9_chgdir("/dd/CMDS", Q9_EXEC);
    } else if (q9_chgdir(p, Q9_EXEC) < 0) {
        put_line(PATH_ERR, "login: can't change the execution directory");
    }
    p = g_field[FIELD_DATA];
    if (!dot(p)) {
        if (q9_chgdir(p, Q9_UPDATE) < 0) {
            put_line(PATH_ERR, "login: can't change the data directory");
        }
    }
    return run(g_field[FIELD_PROG], "login: can't start ");
}

#ifdef Q9_SU
//-------------------------------------------------------------------------------------------------
// Function:     copy_arg
// Description:  Copies a parameter into a buffer (QCC does not accept argv[i][j]).
// Parameter:    char *dst                        target (LINE_MAX bytes)
//               char *src                        parameter
// Return:       -
//-------------------------------------------------------------------------------------------------
static void copy_arg(char *dst, char *src)
{
    long r;

    r = 0;
    while (src[r] != 0 && r < LINE_MAX - 1) {
        dst[r] = src[r];
        r = r + 1;
    }
    dst[r] = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     main (su)
// Description:  Checks name and password, then runs the program of the account with the new
//               user ID.
// Parameter:    int argc                         number of arguments
//               char **argv                      [-p] <name> [,] [<password>]
// Return:       int                              exit status of the program, 1 on error
//-------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
    long i;
    long r;
    long have;
    long n;
    char *a;
    char *p;
    char *pw;

    i = 1;
    a = 0;
    if (i < argc) {
        a = argv[i];
    }
    if (a != 0 && a[0] == '-' && a[1] == 'p' && a[2] == 0) {
        i = i + 1;              // -p: the prompt is not changed anyway
    }
    if (i >= argc) {
        put_line(PATH_ERR, "Syntax: su [-p] <name> [,] [<password>]");
        return 1;
    }
    copy_arg(g_name, argv[i]);
    i = i + 1;
    have = 0;
    g_pass[0] = 0;
    // "name,password" in one word
    for (n = 0; g_name[n] != 0; n = n + 1) {
        if (g_name[n] == ',') {
            g_name[n] = 0;
            copy_arg(g_pass, g_name + n + 1);
            have = 1;
            break;
        }
    }
    if (have == 0 && i < argc) {
        a = argv[i];
        if (a[0] == ',' && a[1] == 0) {
            i = i + 1;
        }
        if (i < argc) {
            copy_arg(g_pass, argv[i]);
            have = 1;
        }
    }
    r = find(g_name, 0);
    if (r < 0) {
        put_line(PATH_ERR, "su: can't open /dd/SYS/password");
        return 1;
    }
    pw = g_field[FIELD_PASS];
    if (r == 1 && pw[0] != 0) {
        if (have == 0) {
            ask_password();
        }
        r = find(g_name, 1);
    }
    if (r != 1) {
        put_line(PATH_ERR, "su: name or password wrong");
        return 1;
    }
    p = g_field[FIELD_IDS];
    n = number(p, &p);
    r = 0;
    if (*p == '.') {
        r = number(p + 1, &p);
    }
    if (q9_suser(n * GROUP_FACTOR + r) < 0) {
        put_line(PATH_ERR, "su: can't set the user ID");
        return 1;
    }
    return run(g_field[FIELD_PROG], "su: can't start ");
}
#else
//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Up to TRIES tries for name and password, then the program of the account.
// Parameter:    int argc                         number of arguments
//               char **argv                      [<name>] for the first try
// Return:       int                              exit status of the program, 1 on failure
//-------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
    long tries;
    long r;
    char *a;
    char *pw;

    for (tries = 0; tries < TRIES; tries = tries + 1) {
        if (tries == 0 && argc > 1) {
            a = argv[1];        // QCC does not accept argv[1][r]
            r = 0;
            while (a[r] != 0 && r < LINE_MAX - 1) {
                g_name[r] = a[r];
                r = r + 1;
            }
            g_name[r] = 0;
        } else {
            put(PATH_OUT, "User name?: ");
            if (read_line(PATH_IN, g_name, LINE_MAX) < 0) {
                return 1;
            }
        }
        g_pass[0] = 0;
        r = find(g_name, 0);
        if (r < 0) {
            put_line(PATH_ERR, "login: can't open /dd/SYS/password");
            return 1;
        }
        pw = g_field[FIELD_PASS];
        if (r == 1 && pw[0] != 0) {
            ask_password();
            r = find(g_name, 1);
        }
        if (r == 1) {
            return start();
        }
        put_line(PATH_ERR, "login: name or password wrong");
    }
    return 1;
}
#endif
