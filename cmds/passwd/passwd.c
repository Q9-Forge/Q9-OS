//-------------------------------------------------------------------------------------------------
// File:        passwd.c
//
// Description: Accounts of the 64-bit systems: change a password, add or remove an account in
//              /dd/SYS/password. Passwords are stored as salted hashes only.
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
// Usage: passwd [name]                  change the own or, as superuser, any password
//        passwd -a name [group.user]    add an account and its home directory
//        passwd -d name                 remove an account
// "passwd super" creates the password file with the first account. From then on sysgo asks for a
// login at the next start.
#define Q9_PUBLISH_LIMIT 4096
#include "q9k_string.h"
#include "../../manager/network/paramblock/publish_file.h"
#include "session.h"

_Static_assert(Q9_PUBLISH_LIMIT == ACCOUNT_FILE_MAX, "the new file fits into the publish buffer");

#define SUPER_NAME      "super"
#define HOME_ROOT       "/r0/HOME"      // volume with owners and permissions
#define HOME_PERM       0x003U          // owner reads and writes
#define ROOT_PERM       0x113U          // owner rw, group and public read
#define DIR_MODE        Q9_UPDATE       // Q$MakDir takes access bits only, no Q9_DIR
#define USER_GROUP      1U              // group of a new account
#define NEW_RECORD      ",128,/dd/CMDS,"   // priority and execution directory
#define SHELL_FIELD     ",q9sh"
#define OWNER_TEXT      12U             // "65535.65535" with the final NUL

static uint8_t updated[ACCOUNT_FILE_MAX];   // new contents of the password file
static uint32_t used;                       // bytes in it
static int overflow;                        // the new contents did not fit

static const struct destination target = {"/dd/SYS", "password", ACCOUNT_FILE,
    "/dd/SYS/password.new", "/dd/SYS/password.old", 0};

//-------------------------------------------------------------------------------------------------
// Function:    fail
// Description: Print an error message.
// Parameter:   const char *text                        what went wrong
//              int32_t error                           negative error number, or 0 for none
// Return:      int32_t                                 exit status 1
//-------------------------------------------------------------------------------------------------
static int32_t fail(const char *text, int32_t error)
{
    q9_puts(Q9_PATH_STDERR, "passwd: ");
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
// Function:    append
// Description: Add bytes to the new password file.
// Parameter:   const char *s                           text
//              uint32_t n                              number of bytes
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void append(const char *s, uint32_t n)
{
    if (n >= sizeof updated - used) { overflow = 1; return; }
    memcpy(updated + used, s, n);
    used += n;
}

//-------------------------------------------------------------------------------------------------
// Function:    append_text
// Description: Add a string to the new password file.
// Parameter:   const char *s                           text
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void append_text(const char *s)
{
    append(s, q9_strlen(s));
}

//-------------------------------------------------------------------------------------------------
// Function:    decimal
// Description: Write a number as text.
// Parameter:   char *out                               receives the digits
//              uint32_t n                              number
// Return:      char *                                  end of the digits
//-------------------------------------------------------------------------------------------------
static char *decimal(char *out, uint32_t n)
{
    char digits[10];
    uint32_t i = 0;

    do { digits[i++] = (char)('0' + n % 10U); n /= 10U; } while (n);
    while (i) *out++ = digits[--i];
    return out;
}

//-------------------------------------------------------------------------------------------------
// Function:    make_salt
// Description: Get a salt for a new password. It must differ between accounts but is no secret,
//              so a system without /rng hashes clock, process number and name instead.
// Parameter:   const char *name                        user name
//              uint8_t *salt                           receives ACCOUNT_SALT bytes
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void make_salt(const char *name, uint8_t salt[ACCOUNT_SALT])
{
    struct {
        struct q9a_time time;
        uint32_t pad0;
        struct q9a_identity id;
        uint64_t ticks;
        char name[ACCOUNT_NAME_MAX];
    } seed;
    uint8_t hash[ACCOUNT_HASH];
    int32_t path = q9_open("/rng", Q9_READ);
    int32_t n = -1;

    if (path >= 0) {
        n = q9_read((uint32_t)path, salt, ACCOUNT_SALT);
        (void)q9_close((uint32_t)path);
    }
    if (n == (int32_t)ACCOUNT_SALT) return;
    memset(&seed, 0, sizeof seed);
    (void)q9_native_call(Q9A_TIME, (uintptr_t)&seed.time, 0, 0, 0);
    (void)q9_native_call(Q9A_ID, (uintptr_t)&seed.id, 0, 0, 0);
    seed.ticks = (uint64_t)q9_native_call(Q9A_TICKS, 0, 0, 0, 0).value;
    memcpy(seed.name, name, q9_strlen(name));
    q9_sha256((const uint8_t *)&seed, sizeof seed, hash);
    memcpy(salt, hash, ACCOUNT_SALT);
}

//-------------------------------------------------------------------------------------------------
// Function:    new_password
// Description: Ask twice for a new password and hash it.
// Parameter:   const char *name                        user name
//              char *field                             receives the password field
// Return:      int32_t                                 0, or 1 after an error message
//-------------------------------------------------------------------------------------------------
static int32_t new_password(const char *name, char field[ACCOUNT_FIELD_MAX])
{
    char first[ACCOUNT_PASS_MAX];
    char second[ACCOUNT_PASS_MAX];
    uint8_t salt[ACCOUNT_SALT];
    int32_t n = session_password("New password: ", first);
    int32_t result = 1;

    if (n < 0) (void)fail("nothing changed", 0);
    else if (n < (int32_t)ACCOUNT_PASS_MIN) (void)fail("the password needs at least 8 characters", 0);
    else if (n >= (int32_t)ACCOUNT_PASS_MAX - 1) (void)fail("the password is too long", 0);
    else if (session_password("Repeat password: ", second) < 0) (void)fail("nothing changed", 0);
    else if (!account_same(first, second)) (void)fail("the passwords differ", 0);
    else {
        make_salt(name, salt);
        account_make(first, salt, field);
        result = 0;
    }
    session_wipe(first, sizeof first);
    session_wipe(second, sizeof second);
    return result;
}

//-------------------------------------------------------------------------------------------------
// Function:    save
// Description: Replace the password file. The new contents are written to a second file, read
//              back and then renamed. The earlier file is removed afterwards.
// Parameter:   void                                    no parameter
// Return:      int32_t                                 exit status
//-------------------------------------------------------------------------------------------------
static int32_t save(void)
{
    int old;
    int rc;

    if (overflow) return fail("the password file would be too large", 0);
    old = read_installed(ACCOUNT_FILE);
    if (old < 0 && old != -Q9_ERR_PNNF) return fail("can't read " ACCOUNT_FILE, old);
    rc = publish_verified(&target, updated, used, old);
    if (rc == Q9_ERR_CEF)
        return fail("/dd/SYS/password.new exists: another passwd is running or was interrupted", 0);
    if (rc) return fail("can't write " ACCOUNT_FILE, -rc);
    (void)remove_file(target.backup);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    valid_name
// Description: Check a name for a new account: a letter, then letters, digits, _ or -.
// Parameter:   const char *s                           name
// Return:      int                                     1 if valid
//-------------------------------------------------------------------------------------------------
static int valid_name(const char *s)
{
    for (const char *p = s; *p; ++p) {
        int letter = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z');
        if (!letter && (p == s || !((*p >= '0' && *p <= '9') || *p == '_' || *p == '-'))) return 0;
    }
    return *s != 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    make_home
// Description: Create the home directory. It belongs to the new user if the volume keeps owners.
// Parameter:   const char *name                        user name
//              uint32_t owner                          user ID
//              char *home                              receives the path, ACCOUNT_PATH_MAX bytes
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void make_home(const char *name, uint32_t owner, char home[ACCOUNT_PATH_MAX])
{
    uint32_t n = sizeof HOME_ROOT - 1U;
    int32_t error = q9_makdir(HOME_ROOT, DIR_MODE, ROOT_PERM);

    memcpy(home, HOME_ROOT "/", n + 1U);
    memcpy(home + n + 1U, name, q9_strlen(name) + 1U);
    if (error < 0 && error != -(int32_t)Q9_ERR_CEF) {
        (void)fail("can't create " HOME_ROOT ", /dd is used as home directory", error);
        memcpy(home, "/dd", sizeof "/dd");
        return;
    }
    /* The creator owns a directory. This process continues as superuser only to write the file,
     * so the directory is created with the ID of the user in between. */
    error = q9_suser(owner);
    if (!error) error = q9_makdir(home, DIR_MODE, HOME_PERM);
    if (error < 0 && error != -(int32_t)Q9_ERR_CEF) (void)fail("can't create the home directory", error);
    (void)q9_suser(0);
}

//-------------------------------------------------------------------------------------------------
// Function:    add
// Description: Add an account.
// Parameter:   const char *file                        current password file
//              const char *name                        user name
//              const char *id                          "group.user", or empty for the next one
// Return:      int32_t                                 exit status
//-------------------------------------------------------------------------------------------------
static int32_t add(const char *file, const char *name, const char *id)
{
    char field[ACCOUNT_FIELD_MAX];
    char home[ACCOUNT_PATH_MAX];
    char text[OWNER_TEXT];
    char *end;
    struct account a;
    const char *s = file;
    uint32_t owner = USER_GROUP << ACCOUNT_GROUP_SHIFT | 1U;

    if (!valid_name(name)) return fail("a name starts with a letter and has letters, digits, _ and -", 0);
    if (*id && !account_owner(id, &owner)) return fail("the user ID must be group.user", 0);
    while (account_next(&s, &a, 0)) {
        if (account_same(a.name, name)) return fail("this account exists", 0);
        if (*id ? a.owner == owner : 0) return fail("this user ID is in use", 0);
        if (!*id && a.owner >> ACCOUNT_GROUP_SHIFT == USER_GROUP && a.owner >= owner) owner = a.owner + 1U;
    }
    if (!*id && owner >> ACCOUNT_GROUP_SHIFT != USER_GROUP) return fail("no free user ID", 0);
    if (new_password(name, field)) return 1;
    if (SUPER_GROUP(owner)) memcpy(home, "/dd", sizeof "/dd");
    else make_home(name, owner, home);
    append_text(file);
    if (used && updated[used-1] != '\r' && updated[used-1] != '\n') append_text("\r");
    append_text(name);
    append_text(",");
    append_text(field);
    append_text(",");
    end = decimal(text, owner >> ACCOUNT_GROUP_SHIFT);
    *end++ = '.';
    *decimal(end, owner & ACCOUNT_ID_MAX) = 0;
    append_text(text);
    append_text(NEW_RECORD);
    append_text(home);
    append_text(SHELL_FIELD "\r");
    if (save()) return 1;
    q9_puts(Q9_PATH_STDOUT, "Account ");
    q9_puts(Q9_PATH_STDOUT, name);
    q9_puts(Q9_PATH_STDOUT, " (");
    q9_puts(Q9_PATH_STDOUT, text);
    q9_puts(Q9_PATH_STDOUT, ") created, home directory ");
    q9_putln(Q9_PATH_STDOUT, home);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    removes_last_super
// Description: Check whether an account is the only one of the superuser group.
// Parameter:   const char *file                        current password file
//              const char *name                        account to be removed
// Return:      int                                     1 if no other superuser is left
//-------------------------------------------------------------------------------------------------
static int removes_last_super(const char *file, const char *name)
{
    struct account a;

    while (account_next(&file, &a, 0))
        if (SUPER_GROUP(a.owner) && !account_same(a.name, name)) return 0;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:    change
// Description: Replace the password field of a line, or leave the line out.
// Parameter:   const char *file                        current password file
//              const char *line                        start of the line in file
//              const char *field                       new password field, or NULL to remove it
// Return:      int32_t                                 exit status
//-------------------------------------------------------------------------------------------------
static int32_t change(const char *file, const char *line, const char *field)
{
    const char *s = line;

    append(file, (uint32_t)(line - file));
    while (*s && *s != ',') ++s;
    if (field) {
        append(line, (uint32_t)(s + 1 - line));
        append_text(field);
        for (++s; *s && *s != ',' && *s != '\r' && *s != '\n'; ++s) { }
    } else {
        while (*s && *s != '\r' && *s != '\n') ++s;
        if (*s) ++s;
    }
    append_text(s);
    return save();
}

//-------------------------------------------------------------------------------------------------
// Function:    find_owner
// Description: Look up the account of a user ID.
// Parameter:   const char *file                        current password file
//              uint32_t owner                          user ID
//              char *name                              receives the name
// Return:      int                                     1 if found
//-------------------------------------------------------------------------------------------------
static int find_owner(const char *file, uint32_t owner, char name[ACCOUNT_NAME_MAX])
{
    struct account a;

    while (account_next(&file, &a, 0)) {
        if (a.owner != owner) continue;
        memcpy(name, a.name, sizeof a.name);
        return 1;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    q9_main_native
// Description: Read the command line and run the request.
// Parameter:   const char *params                      command line
//              uint32_t size                           its length
// Return:      int32_t                                 exit status
//-------------------------------------------------------------------------------------------------
int32_t q9_main_native(const char *params, uint32_t size)
{
    static char file[ACCOUNT_FILE_MAX];
    const char *end = params + size;
    const char *line;
    char word[ACCOUNT_NAME_MAX];
    char id[ACCOUNT_NAME_MAX];
    char extra[2];
    char password[ACCOUNT_PASS_MAX];
    char field[ACCOUNT_FIELD_MAX];
    char option = 0;
    struct account a;
    uint32_t owner;
    int32_t got;
    int ok;

    ok = session_word(&params, end, word, sizeof word);
    if (ok && word[0] == '-' && (word[1] == 'a' || word[1] == 'd') && !word[2]) {
        option = word[1];
        ok = session_word(&params, end, word, sizeof word) && word[0];
    }
    ok = ok && session_word(&params, end, id, sizeof id) && session_word(&params, end, extra, sizeof extra);
    if (!ok || extra[0] || word[0] == '-' || (id[0] && option != 'a')) {
        q9_putln(Q9_PATH_STDOUT, "Usage: passwd [name]                  change a password");
        q9_putln(Q9_PATH_STDOUT, "       passwd -a name [group.user]    add an account");
        q9_putln(Q9_PATH_STDOUT, "       passwd -d name                 remove an account");
        return !account_same(word, "-?");
    }
    got = session_owner(&owner);
    if (got < 0) return fail("can't read the user ID", got);
    got = session_load(file);
    if (got == -(int32_t)Q9_ERR_PNNF && SUPER_GROUP(owner)) {
        file[0] = 0;
        if (option || (word[0] && !account_same(word, SUPER_NAME)))
            return fail("there are no accounts yet, start with: passwd super", 0);
        got = add(file, SUPER_NAME, "0.0");
        if (!got) q9_putln(Q9_PATH_STDOUT, "The system asks for a login from the next start on.");
        return got;
    }
    if (got < 0) return fail("can't read " ACCOUNT_FILE, got);
    if (option && !SUPER_GROUP(owner)) return fail("only the superuser can do this", 0);
    if (option == 'a') return add(file, word, id);
    if (!word[0] && !find_owner(file, owner, word)) return fail("there is no account for this user", 0);
    if (!account_find(file, word, &a, &line)) return fail("no such account", 0);
    if (option == 'd') {
        if (SUPER_GROUP(a.owner) && removes_last_super(file, word))
            return fail("this is the last superuser account", 0);
        return change(file, line, 0);
    }
    if (!SUPER_GROUP(owner)) {
        if (a.owner != owner) return fail("only the superuser can change other passwords", 0);
        if (a.pass[0]) {
            got = session_password("Current password: ", password);
            if (got < 0) return fail("nothing changed", 0);
            ok = account_check(a.pass, password);
            session_wipe(password, sizeof password);
            if (!ok) return fail("wrong password", 0);
        }
    }
    if (new_password(word, field)) return 1;
    got = q9_suser(0);
    if (got < 0) return fail("can't write " ACCOUNT_FILE, got);
    if (change(file, line, field)) return 1;
    q9_putln(Q9_PATH_STDOUT, "Password changed.");
    return 0;
}
