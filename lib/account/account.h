//-------------------------------------------------------------------------------------------------
// File:        account.h
//
// Description: User accounts of the 64-bit systems: reads /dd/SYS/password and checks hashed
//              passwords (PBKDF2 with HMAC-SHA-256). Used by login, su and passwd.
//              All functions are static: every program includes this file once.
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
// One account per line, seven fields separated by commas:
//   name,password,group.user,priority,execution dir,data dir,program
// Password field:
//   empty                           login without a password
//   $q9p$<rounds>$<salt>$<hash>     hash, salt and hash in hexadecimal digits
//   anything else                   locked, no password matches (also clear text)
// Lines that start with # or * are comments.
#ifndef Q9_ACCOUNT_H
#define Q9_ACCOUNT_H
#include <stdint.h>
#include "q9sha256.h"

#define ACCOUNT_FILE        "/dd/SYS/password"
#define ACCOUNT_FILE_MAX    4096U       // largest password file, with the final NUL
#define ACCOUNT_LINE_MAX    384U        // longest line, with the final NUL
#define ACCOUNT_NAME_MAX    32U         // user name, with the final NUL
#define ACCOUNT_PATH_MAX    64U         // directory or program, with the final NUL
#define ACCOUNT_PASS_MIN    8U          // shortest new password in bytes
#define ACCOUNT_PASS_MAX    64U         // longest password, with the final NUL
#define ACCOUNT_SALT        16U         // bytes of the salt
#define ACCOUNT_HASH        32U         // bytes of the hash
#define ACCOUNT_BLOCK       64U         // block size of SHA-256 in bytes
#define ACCOUNT_ROUNDS      100000U     // rounds for new passwords
#define ACCOUNT_ROUNDS_MAX  10000000U   // a larger number in the file counts as damaged
#define ACCOUNT_MARK        "$q9p$"     // start of a hashed password field
#define ACCOUNT_FIELD_MAX   128U        // password field, with the final NUL
#define ACCOUNT_GROUP_SHIFT 16U         // owner = group << 16 | user
#define ACCOUNT_ID_MAX      65535U      // largest group or user number

struct account {
    char name[ACCOUNT_NAME_MAX];
    char pass[ACCOUNT_FIELD_MAX];
    char exec[ACCOUNT_PATH_MAX];
    char data[ACCOUNT_PATH_MAX];
    char program[ACCOUNT_PATH_MAX];
    uint32_t owner;
};

//-------------------------------------------------------------------------------------------------
// Function:    account_field
// Description: Copy one field of a line.
// Parameter:   const char *s                           start of the field
//              char *out                               receives the text
//              uint32_t max                            size of out
//              int *ok                                 cleared if the field does not fit
// Return:      const char *                            next field, or the end of the line
//-------------------------------------------------------------------------------------------------
static const char *account_field(const char *s, char *out, uint32_t max, int *ok)
{
    uint32_t n = 0;

    while (*s && *s != ',' && *s != '\r' && *s != '\n') {
        if (n + 1 < max) out[n++] = *s;
        else *ok = 0;
        ++s;
    }
    out[n] = 0;
    return *s == ',' ? s + 1 : s;
}

//-------------------------------------------------------------------------------------------------
// Function:    account_number
// Description: Read a decimal number.
// Parameter:   const char **s                          text, advanced past the digits
//              uint32_t max                            largest accepted value
//              uint32_t *value                         receives the number
// Return:      int                                     1 if there was a valid number
//-------------------------------------------------------------------------------------------------
static int account_number(const char **s, uint32_t max, uint32_t *value)
{
    uint64_t n = 0;
    const char *p = *s;

    while (*p >= '0' && *p <= '9') {
        n = n * 10U + (uint32_t)(*p++ - '0');
        if (n > max) return 0;
    }
    if (p == *s) return 0;
    *s = p;
    *value = (uint32_t)n;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:    account_owner
// Description: Read "group.user".
// Parameter:   const char *s                           text
//              uint32_t *owner                         receives group << 16 | user
// Return:      int                                     1 if the text is valid
//-------------------------------------------------------------------------------------------------
static int account_owner(const char *s, uint32_t *owner)
{
    uint32_t group;
    uint32_t user;

    if (!account_number(&s, ACCOUNT_ID_MAX, &group) || *s++ != '.' ||
        !account_number(&s, ACCOUNT_ID_MAX, &user) || *s) return 0;
    *owner = group << ACCOUNT_GROUP_SHIFT | user;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:    account_next
// Description: Read the next valid account. Comments and damaged lines are skipped.
// Parameter:   const char **s                          text, advanced to the next line
//              struct account *a                       receives the account
//              const char **line                       receives the start of its line, or NULL
// Return:      int                                     1 if there was an account, 0 at the end
//-------------------------------------------------------------------------------------------------
static int account_next(const char **s, struct account *a, const char **line)
{
    char text[ACCOUNT_NAME_MAX];

    while (**s) {
        const char *start = *s;
        const char *p = start;
        int ok = 1;

        while (**s && **s != '\r' && **s != '\n') ++*s;
        if (**s) ++*s;
        if (*start == '#' || *start == '*') continue;
        p = account_field(p, a->name, sizeof a->name, &ok);
        p = account_field(p, a->pass, sizeof a->pass, &ok);
        p = account_field(p, text, sizeof text, &ok);
        if (!ok || !a->name[0] || !account_owner(text, &a->owner)) continue;
        p = account_field(p, text, sizeof text, &ok);           // priority, not applied yet
        p = account_field(p, a->exec, sizeof a->exec, &ok);
        p = account_field(p, a->data, sizeof a->data, &ok);
        (void)account_field(p, a->program, sizeof a->program, &ok);
        if (!ok) continue;
        if (line) *line = start;
        return 1;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    account_same
// Description: Compare two strings.
// Parameter:   const char *a                           first string
//              const char *b                           second string
// Return:      int                                     1 if equal
//-------------------------------------------------------------------------------------------------
static int account_same(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

//-------------------------------------------------------------------------------------------------
// Function:    account_find
// Description: Look up an account by name.
// Parameter:   const char *text                        contents of the password file
//              const char *name                        user name
//              struct account *a                       receives the account
//              const char **line                       receives the start of its line, or NULL
// Return:      int                                     1 if found
//-------------------------------------------------------------------------------------------------
static int account_find(const char *text, const char *name, struct account *a, const char **line)
{
    while (account_next(&text, a, line))
        if (account_same(a->name, name)) return 1;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    account_hmac
// Description: HMAC-SHA-256 of a short message.
// Parameter:   const uint8_t *key                      key, filled with zeros to one block
//              const uint8_t *data                     message
//              uint32_t size                           bytes, at most ACCOUNT_HASH
//              uint8_t *out                            receives ACCOUNT_HASH bytes
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void account_hmac(const uint8_t key[ACCOUNT_BLOCK], const uint8_t *data, uint32_t size,
                         uint8_t out[ACCOUNT_HASH])
{
    uint8_t text[ACCOUNT_BLOCK + ACCOUNT_HASH];
    uint32_t i;

    for (i = 0; i < ACCOUNT_BLOCK; ++i) text[i] = key[i] ^ 0x36U;       // inner pad of HMAC
    for (i = 0; i < size; ++i) text[ACCOUNT_BLOCK + i] = data[i];
    q9_sha256(text, ACCOUNT_BLOCK + size, out);
    for (i = 0; i < ACCOUNT_BLOCK; ++i) text[i] = key[i] ^ 0x5cU;       // outer pad of HMAC
    for (i = 0; i < ACCOUNT_HASH; ++i) text[ACCOUNT_BLOCK + i] = out[i];
    q9_sha256(text, sizeof text, out);
}

//-------------------------------------------------------------------------------------------------
// Function:    account_derive
// Description: PBKDF2 with HMAC-SHA-256, one output block.
// Parameter:   const char *password                    password, at most ACCOUNT_PASS_MAX - 1 bytes
//              const uint8_t *salt                     ACCOUNT_SALT bytes
//              uint32_t rounds                         number of rounds, at least 1
//              uint8_t *out                            receives ACCOUNT_HASH bytes
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void account_derive(const char *password, const uint8_t salt[ACCOUNT_SALT], uint32_t rounds,
                           uint8_t out[ACCOUNT_HASH])
{
    uint8_t key[ACCOUNT_BLOCK];
    uint8_t first[ACCOUNT_SALT + 4U];       // salt and the big-endian block number 1
    uint8_t u[ACCOUNT_HASH];
    uint32_t i;
    uint32_t n = 0;

    for (; n < ACCOUNT_BLOCK && password[n]; ++n) key[n] = (uint8_t)password[n];
    for (; n < ACCOUNT_BLOCK; ++n) key[n] = 0;
    for (i = 0; i < ACCOUNT_SALT; ++i) first[i] = salt[i];
    for (; i < sizeof first; ++i) first[i] = 0;
    first[sizeof first - 1] = 1;
    account_hmac(key, first, sizeof first, u);
    for (i = 0; i < ACCOUNT_HASH; ++i) out[i] = u[i];
    while (--rounds) {
        account_hmac(key, u, sizeof u, u);
        for (i = 0; i < ACCOUNT_HASH; ++i) out[i] ^= u[i];
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    account_hex
// Description: Read bytes written as hexadecimal digits.
// Parameter:   const char **s                          text, advanced past the digits
//              uint8_t *out                            receives the bytes
//              uint32_t size                           number of bytes
// Return:      int                                     1 if all digits are valid
//-------------------------------------------------------------------------------------------------
static int account_hex(const char **s, uint8_t *out, uint32_t size)
{
    for (uint32_t i = 0; i < 2U * size; ++i) {
        char c = *(*s)++;
        uint8_t v;
        if (c >= '0' && c <= '9') v = (uint8_t)(c - '0');
        else if (c >= 'a' && c <= 'f') v = (uint8_t)(c - 'a' + 10);
        else return 0;
        out[i / 2] = i & 1U ? (uint8_t)(out[i / 2] << 4 | v) : v;
    }
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:    account_check
// Description: Check a password against the password field. The comparison takes the same time
//              for every wrong hash.
// Parameter:   const char *field                       password field of the account
//              const char *password                    password typed by the user
// Return:      int                                     1 if the password is right
//-------------------------------------------------------------------------------------------------
static int account_check(const char *field, const char *password)
{
    uint8_t salt[ACCOUNT_SALT];
    uint8_t want[ACCOUNT_HASH];
    uint8_t have[ACCOUNT_HASH];
    uint32_t rounds;
    uint8_t different = 0;
    const char *mark = ACCOUNT_MARK;

    if (!*field) return 1;
    while (*mark) if (*field++ != *mark++) return 0;
    if (!account_number(&field, ACCOUNT_ROUNDS_MAX, &rounds) || !rounds || *field++ != '$' ||
        !account_hex(&field, salt, sizeof salt) || *field++ != '$' ||
        !account_hex(&field, want, sizeof want) || *field) return 0;
    account_derive(password, salt, rounds, have);
    for (uint32_t i = 0; i < ACCOUNT_HASH; ++i) different |= have[i] ^ want[i];
    return !different;
}

//-------------------------------------------------------------------------------------------------
// Function:    account_make
// Description: Build the password field for a new password.
// Parameter:   const char *password                    new password
//              const uint8_t *salt                     ACCOUNT_SALT random bytes
//              char *out                               receives the text, ACCOUNT_FIELD_MAX bytes
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
__attribute__((unused))
static void account_make(const char *password, const uint8_t salt[ACCOUNT_SALT],
                         char out[ACCOUNT_FIELD_MAX])
{
    static const char digits[] = "0123456789abcdef";
    uint8_t hash[ACCOUNT_HASH];
    char number[10];
    uint32_t n = 0;
    uint32_t rounds = ACCOUNT_ROUNDS;

    account_derive(password, salt, rounds, hash);
    for (const char *s = ACCOUNT_MARK; *s; ++s) *out++ = *s;
    while (rounds) { number[n++] = (char)('0' + rounds % 10U); rounds /= 10U; }
    while (n) *out++ = number[--n];
    *out++ = '$';
    for (n = 0; n < ACCOUNT_SALT; ++n) { *out++ = digits[salt[n] >> 4]; *out++ = digits[salt[n] & 15U]; }
    *out++ = '$';
    for (n = 0; n < ACCOUNT_HASH; ++n) { *out++ = digits[hash[n] >> 4]; *out++ = digits[hash[n] & 15U]; }
    *out = 0;
}
#endif
