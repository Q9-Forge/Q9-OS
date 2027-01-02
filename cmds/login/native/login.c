//-------------------------------------------------------------------------------------------------
// File:        login.c
//
// Description: Login of the 64-bit systems: asks for name and password, checks them against the
//              hashed passwords in /dd/SYS/password, sets user ID, directories and environment
//              and runs the program of the account. Built with -DQ9_SU it is su: a shell with
//              another user ID in the current directories.
// Owner:       afoe / cla
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 27-01-01| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Usage: login [name]          su [name]
// Without a password file there are no accounts yet. login then starts the shell right away.
#include "session.h"

#ifdef Q9_SU
#define PROGRAM         "su"
#else
#define PROGRAM         "login"
#endif
#define TRIES           3           // login tries
#define TRY_TICKS       200U        // pause after a wrong password (2 s)
#define PARAM_MAX       1024        // parameter block of the shell
#define ENV_MAX         (ACCOUNT_PATH_MAX + 8U)     // longest environment string
#define ENV_COUNT       4           // HOME, USER, SHELL, PATH
#define STD_PATHS       3U          // paths passed to the program
#define SUPER_NAME      "super"     // default account of su
#define DEFAULT_SHELL   "q9sh"
#define DEFAULT_EXEC    "/dd/CMDS"
#define DEFAULT_DATA    "/dd"
// Takes as long as a real account, so the time does not tell which names exist.
#define NO_ACCOUNT      "$q9p$100000$00000000000000000000000000000000$" \
                        "0000000000000000000000000000000000000000000000000000000000000000"

extern long q9_mkparam(char *buf, long size, char *prog, char *args, char **env, long envc);

//-------------------------------------------------------------------------------------------------
// Function:    fail
// Description: Print an error message.
// Parameter:   const char *text                        what went wrong
//              int32_t error                           negative error number, or 0 for none
// Return:      int32_t                                 exit status 1
//-------------------------------------------------------------------------------------------------
static int32_t fail(const char *text, int32_t error)
{
    q9_puts(Q9_PATH_STDERR, PROGRAM ": ");
    if (error) {
        q9_puts(Q9_PATH_STDERR, text);
        q9_puts(Q9_PATH_STDERR, " - ");
        (void)q9_perr(Q9_PATH_STDERR, (uint32_t)-error);
    } else {
        q9_putln(Q9_PATH_STDERR, text);
    }
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:    variable
// Description: Build an environment string.
// Parameter:   char *out                               receives ENV_MAX bytes at most
//              const char *name                        name with the equal sign
//              const char *value                       value
// Return:      char *                                  out
//-------------------------------------------------------------------------------------------------
static char *variable(char *out, const char *name, const char *value)
{
    uint32_t n = 0;

    while (*name) out[n++] = *name++;
    while (*value && n + 1U < ENV_MAX) out[n++] = *value++;
    out[n] = 0;
    return out;
}

//-------------------------------------------------------------------------------------------------
// Function:    run
// Description: Start the program of the account with its environment and wait for it.
// Parameter:   struct account *a                       account, the program field may be changed
// Return:      int32_t                                 exit status of the program
//-------------------------------------------------------------------------------------------------
static int32_t run(struct account *a)
{
    char text[ENV_COUNT][ENV_MAX];
    char block[PARAM_MAX];
    char *env[ENV_COUNT];
    char *args = a->program;
    uint32_t status = 0;
    int32_t pid;
    int32_t got;
    long size;

    while (*args && *args != ' ') ++args;
    if (*args) *args++ = 0;
    env[0] = variable(text[0], "HOME=", a->data);
    env[1] = variable(text[1], "USER=", a->name);
    env[2] = variable(text[2], "SHELL=", a->program);
    env[3] = variable(text[3], "PATH=", a->exec);
    size = q9_mkparam(block, sizeof block, a->program, args, env, ENV_COUNT);
    if (size < 0) return fail("bad program in the account", 0);
    pid = q9_fork_load(a->program, block, (uint32_t)size, STD_PATHS);
    if (pid < 0) return fail("can't start the shell", pid);
    do got = q9_wait(&status); while (got >= 0 && got != pid);
    return (int32_t)status;
}

//-------------------------------------------------------------------------------------------------
// Function:    defaults
// Description: Fill in the fields an account may leave open.
// Parameter:   struct account *a                       account
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void defaults(struct account *a)
{
    int ok = 1;

    if (!a->exec[0] || account_same(a->exec, "."))
        (void)account_field(DEFAULT_EXEC, a->exec, sizeof a->exec, &ok);
    if (!a->data[0] || account_same(a->data, "."))
        (void)account_field(DEFAULT_DATA, a->data, sizeof a->data, &ok);
    if (!a->program[0]) (void)account_field(DEFAULT_SHELL, a->program, sizeof a->program, &ok);
}

//-------------------------------------------------------------------------------------------------
// Function:    start
// Description: Become the user of the account and run its program.
// Parameter:   struct account *a                       account
// Return:      int32_t                                 exit status
//-------------------------------------------------------------------------------------------------
static int32_t start(struct account *a)
{
    int32_t error;

    defaults(a);
#ifndef Q9_SU
    error = q9_chgdir(a->exec, Q9_EXEC);
    if (error < 0) (void)fail("can't open the execution directory", error);
    error = q9_chgdir(a->data, Q9_UPDATE);
    if (error < 0) {
        (void)fail("can't open the home directory", error);
        (void)q9_chgdir(DEFAULT_DATA, Q9_UPDATE);
    }
#endif
    error = q9_suser(a->owner);
    if (error < 0) return fail("can't set the user ID", error);
    return run(a);
}

//-------------------------------------------------------------------------------------------------
// Function:    q9_main_native
// Description: Ask for name and password, then start the session.
// Parameter:   const char *params                      command line
//              uint32_t size                           its length
// Return:      int32_t                                 exit status
//-------------------------------------------------------------------------------------------------
int32_t q9_main_native(const char *params, uint32_t size)
{
    char file[ACCOUNT_FILE_MAX];
    char name[ACCOUNT_NAME_MAX];
    char password[ACCOUNT_PASS_MAX];
    struct account a;
    uint32_t owner;
    int32_t got;

    if (q9_help_requested(params, size)) {
        q9_putln(Q9_PATH_STDOUT, "Usage: " PROGRAM " [name]");
        return 0;
    }
    if (!session_word(&params, params + size, name, sizeof name)) return fail("name too long", 0);
    got = session_owner(&owner);
    if (got < 0) return fail("can't read the user ID", got);
    got = session_load(file);
#ifdef Q9_SU
    if (got < 0) return fail("can't read " ACCOUNT_FILE, got);
    if (!name[0]) (void)variable(name, SUPER_NAME, "");
    int known = account_find(file, name, &a, 0);
    int right = known;
    if (!SUPER_GROUP(owner)) {
        got = session_password("Password: ", password);
        if (got < 0) return 1;
        right = account_check(known ? a.pass : NO_ACCOUNT, password) && known;
        session_wipe(password, sizeof password);
    }
    if (right) return start(&a);
    (void)q9_sleep(TRY_TICKS);
    return fail("name or password wrong", 0);
#else
    if (got == -(int32_t)Q9_ERR_PNNF && SUPER_GROUP(owner)) {
        for (uint32_t i = 0; i < sizeof a; ++i) ((char *)&a)[i] = 0;
        (void)variable(a.name, SUPER_NAME, "");
        return start(&a);
    }
    if (got < 0) return fail("can't read " ACCOUNT_FILE, got);
    for (int tries = 0; tries < TRIES; ++tries) {
        if (tries || !name[0]) {
            got = session_line("User name: ", name, sizeof name);
            if (got <= 0) return 1;
        }
        int known = account_find(file, name, &a, 0);
        int right = known;
        if (!known || a.pass[0]) {
            got = session_password("Password: ", password);
            if (got < 0) return 1;
            right = account_check(known ? a.pass : NO_ACCOUNT, password) && known;
            session_wipe(password, sizeof password);
        }
        if (right) return start(&a);
        (void)q9_sleep(TRY_TICKS);
        (void)fail("name or password wrong", 0);
    }
    return 1;
#endif
}
