//-------------------------------------------------------------------------------------------------
// File:        session.h
//
// Description: Terminal and file access shared by login, su and passwd on the 64-bit systems: load the
//              password file, ask for a password without echo, own user ID.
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
#ifndef Q9_SESSION_H
#define Q9_SESSION_H
#include "abi.h"
#include "native_call.h"
#include "q9rt.h"
#include "q9help.h"
#include "q9scf_options.h"
#include "account.h"

#define SUPER_GROUP(owner)  (!((owner) >> ACCOUNT_GROUP_SHIFT))     // group 0 may do everything

//-------------------------------------------------------------------------------------------------
// Function:    session_load
// Description: Read the password file.
// Parameter:   char *text                              receives ACCOUNT_FILE_MAX bytes at most
// Return:      int32_t                                 size, or a negative error number
//-------------------------------------------------------------------------------------------------
static int32_t session_load(char text[ACCOUNT_FILE_MAX])
{
    uint32_t size = 0;
    int32_t n = 0;
    int32_t path = q9_open(ACCOUNT_FILE, Q9_READ);

    if (path < 0) return path;
    while (size < ACCOUNT_FILE_MAX && (n = q9_read((uint32_t)path, text + size, ACCOUNT_FILE_MAX - size)) > 0)
        size += (uint32_t)n;
    (void)q9_close((uint32_t)path);
    if (n < 0 && n != -(int32_t)Q9_ERR_EOF) return n;
    if (size == ACCOUNT_FILE_MAX) return -(int32_t)Q9_ERR_PARAM;    // no room for the final NUL
    text[size] = 0;
    return (int32_t)size;
}

//-------------------------------------------------------------------------------------------------
// Function:    session_line
// Description: Ask for one line.
// Parameter:   const char *prompt                      text of the prompt
//              char *out                               receives the line without its end
//              uint32_t max                            size of out
// Return:      int32_t                                 length, or a negative error number
//-------------------------------------------------------------------------------------------------
static int32_t session_line(const char *prompt, char *out, uint32_t max)
{
    int32_t n;

    q9_puts(Q9_PATH_STDOUT, prompt);
    n = q9_readprompt(Q9_PATH_STDIN, out, max - 1U);
    if (n < 0) { out[0] = 0; return n; }
    while (n && (out[n-1] == '\r' || out[n-1] == '\n')) --n;
    out[n] = 0;
    return n;
}

//-------------------------------------------------------------------------------------------------
// Function:    session_password
// Description: Ask for a password with the echo of the terminal switched off. Interrupt keys end
//              the prompt with an error, so the echo always comes back.
// Parameter:   const char *prompt                      text of the prompt
//              char *out                               receives ACCOUNT_PASS_MAX bytes at most
// Return:      int32_t                                 length, or a negative error number
//-------------------------------------------------------------------------------------------------
static int32_t session_password(const char *prompt, char out[ACCOUNT_PASS_MAX])
{
    struct q9a_scf_path_options options;
    int terminal = q9_getopt(Q9_PATH_STDIN, (char *)&options) >= 0;
    uint8_t echo = terminal ? options.pd_echo : 0;
    int32_t n;

    if (terminal) {
        options.pd_echo = 0;
        n = q9_setopt(Q9_PATH_STDIN, (char *)&options);
        if (n < 0) return n;
    }
    n = session_line(prompt, out, ACCOUNT_PASS_MAX);
    if (terminal) {
        options.pd_echo = echo;
        (void)q9_setopt(Q9_PATH_STDIN, (char *)&options);
        q9_putln(Q9_PATH_STDOUT, "");
    }
    return n;
}

//-------------------------------------------------------------------------------------------------
// Function:    session_wipe
// Description: Clear a password in memory.
// Parameter:   void *data                              memory to clear
//              uint32_t size                           number of bytes
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void session_wipe(void *data, uint32_t size)
{
    volatile uint8_t *p = data;

    while (size--) *p++ = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    session_owner
// Description: User ID of this process.
// Parameter:   uint32_t *owner                         receives group << 16 | user
// Return:      int32_t                                 0, or a negative error number
//-------------------------------------------------------------------------------------------------
static int32_t session_owner(uint32_t *owner)
{
    struct q9a_identity id = {0};
    int32_t error = (int32_t)q9_native_call(Q9A_ID, (uintptr_t)&id, 0, 0, 0).value;

    *owner = id.owner;
    return error < 0 ? error : 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    session_word
// Description: Take the next word of the command line.
// Parameter:   const char **s                          command line, advanced past the word
//              const char *end                         end of the command line
//              char *out                               receives the word, empty at the end
//              uint32_t max                            size of out
// Return:      int                                     0 if the word is too long, else 1
//-------------------------------------------------------------------------------------------------
static int session_word(const char **s, const char *end, char *out, uint32_t max)
{
    uint32_t n = 0;
    int ok = 1;

    while (*s < end && (**s == ' ' || **s == '\t')) ++*s;
    while (*s < end && **s && **s != '\r' && **s != ' ' && **s != '\t') {
        if (n + 1U < max) out[n++] = **s;
        else ok = 0;
        ++*s;
    }
    out[n] = 0;
    return ok;
}
#endif
