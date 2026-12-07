//-------------------------------------------------------------------------------------------------
// File:         login_x86.c
//
// Description:  Standalone Q9/x86 "login" command: prompts for user name and optional password,
//               validates against /dd/SYS/password (format: user,pass,grp.usr,prio,xdir,ddir,sh),
//               sets user ID via Q$SUser, sets directories and forks the user's shell.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 3)                           | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rt_x86.h"

#define SS_OPT          0x00U
#define OPT_LEN         32U
#define LINE_MAX        128U

typedef struct {
    char user[32];
    char pass[32];
    char xdir[48];
    char ddir[48];
    char shell[32];
    uint32_t uid;
    int found;
} PassEntry;

#pragma GCC visibility push(hidden)

static void strip_eol(char *s, int32_t n)
{
    while (n > 0 && (s[n - 1] == '\r' || s[n - 1] == '\n'))
        --n;
    s[n] = '\0';
}

static uint32_t parse_uid(const char *s)
{
    uint32_t grp = 0U;
    uint32_t usr = 0U;

    while (*s >= '0' && *s <= '9') {
        grp = grp * 10U + (uint32_t)(*s - '0');
        ++s;
    }
    if (*s == '.') {
        ++s;
        while (*s >= '0' && *s <= '9') {
            usr = usr * 10U + (uint32_t)(*s - '0');
            ++s;
        }
    }
    return (grp << 16) | (usr & 0xFFFFU);
}

static const char *next_field(const char *p, char *out, uint32_t max)
{
    uint32_t n = 0U;

    while (*p != '\0' && *p != ',' && *p != '\r' && *p != '\n') {
        if (n + 1U < max)
            out[n++] = *p;
        ++p;
    }
    out[n] = '\0';
    if (*p == ',')
        ++p;
    return p;
}

static void lookup_user(const char *want, PassEntry *e)
{
    int32_t p;
    char line[LINE_MAX];

    memset(e, 0, sizeof(*e));
    p = q9_open("/dd/SYS/password", Q9_READ);
    if (p < 0) {
        if (q9_streq(want, "root")) {
            memcpy(e->user, "root", 5U);
            memcpy(e->xdir, "/dd/CMDS", 9U);
            memcpy(e->ddir, "/dd", 4U);
            memcpy(e->shell, "q9sh", 5U);
            e->uid = 0U;
            e->found = 1;
        }
        return;
    }

    for (;;) {
        int32_t n = q9_readln((uint32_t)p, line, sizeof(line) - 1U);
        const char *cur;
        char uid_str[24];
        char prio_str[16];

        if (n <= 0)
            break;
        strip_eol(line, n);
        if (line[0] == '\0' || line[0] == '#' || line[0] == '*')
            continue;
        cur = next_field(line, e->user, sizeof(e->user));
        if (!q9_streq(e->user, want))
            continue;
        cur = next_field(cur, e->pass, sizeof(e->pass));
        cur = next_field(cur, uid_str, sizeof(uid_str));
        cur = next_field(cur, prio_str, sizeof(prio_str));
        cur = next_field(cur, e->xdir, sizeof(e->xdir));
        cur = next_field(cur, e->ddir, sizeof(e->ddir));
        (void)next_field(cur, e->shell, sizeof(e->shell));
        e->uid = parse_uid(uid_str);
        if (e->shell[0] == '\0')
            memcpy(e->shell, "q9sh", 5U);
        e->found = 1;
        break;
    }
    (void)q9_close((uint32_t)p);
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    char user[32];
    char pass[32];
    PassEntry entry;
    int32_t n;
    int32_t pid;

    (void)state;
    (void)fp;
    q9_puts(Q9_PATH_STDOUT, "User name: ");
    n = q9_readln(Q9_PATH_STDIN, user, sizeof(user) - 1U);
    if (n <= 0)
        return 1;
    strip_eol(user, n);
    if (user[0] == '\0')
        return 1;

    lookup_user(user, &entry);
    if (!entry.found) {
        q9_putln(Q9_PATH_STDERR, "login: invalid user");
        return 1;
    }

    if (entry.pass[0] != '\0') {
        uint8_t opt[OPT_LEN];
        int has_opt = (q9_getstat(Q9_PATH_STDIN, SS_OPT, opt) == 0);
        uint8_t saved_echo = has_opt ? opt[4] : 1U;

        if (has_opt) {
            opt[4] = 0U;
            (void)q9_setstat(Q9_PATH_STDIN, SS_OPT, opt);
        }
        q9_puts(Q9_PATH_STDOUT, "Password: ");
        n = q9_readln(Q9_PATH_STDIN, pass, sizeof(pass) - 1U);
        if (has_opt) {
            opt[4] = saved_echo;
            (void)q9_setstat(Q9_PATH_STDIN, SS_OPT, opt);
        }
        q9_putln(Q9_PATH_STDOUT, "");
        if (n < 0)
            return 1;
        strip_eol(pass, n);
        if (!q9_streq(pass, entry.pass)) {
            q9_putln(Q9_PATH_STDERR, "login: invalid password");
            return 1;
        }
    }

    (void)q9_suser(entry.uid);
    if (entry.ddir[0] != '\0')
        (void)q9_chgdir(entry.ddir, (uint16_t)(Q9_DIR | Q9_UPDATE));
    if (entry.xdir[0] != '\0')
        (void)q9_chgdir(entry.xdir, (uint16_t)(Q9_DIR | Q9_EXEC));

    q9_puts(Q9_PATH_STDOUT, "Logged in as ");
    q9_putln(Q9_PATH_STDOUT, entry.user);

    pid = q9_fork(entry.shell, "", 1U, 3U);
    if (pid == -(int32_t)Q9_ERR_MNF && q9_load(entry.shell, Q9_EXEC | Q9_READ) == 0)
        pid = q9_fork(entry.shell, "", 1U, 3U);
    if (pid < 0) {
        q9_puts(Q9_PATH_STDERR, "login: cannot start shell (error ");
        q9_putu32(Q9_PATH_STDERR, (uint32_t)(-pid));
        q9_putln(Q9_PATH_STDERR, ")");
        return 1;
    }
    for (;;) {
        uint32_t st = 0U;
        int32_t got = q9_wait(&st);
        if (got == pid || got < 0)
            break;
    }
    return 0;
}

#pragma GCC visibility pop
