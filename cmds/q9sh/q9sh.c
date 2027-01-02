//-------------------------------------------------------------------------------------------------
// File:         q9sh.c
//
// Description:  Shell of the Q9-System for procedure files: runs commands with parameters, I/O
//               redirection, pipes, background jobs, command lists, environment variables and
//               procedure files.
// Owner:        cla / afoe
// Version:      0.19
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version in Q9-OS                                                 | cla
// 26-12-11| 0.11| q9sh_native only for 64-bit ports: no static state on x86 and ESP32      | cla
// 26-12-12| 0.12| Allow redirection immediately after a command or argument                 | codex
// 26-12-13| 0.13| Procedure file only for files that are no module (bad module ID); a     | cla
//         |     | module that fails to load (CRC, header, fixups) reports its error        |
// 26-12-13| 0.14| State of main at file scope (QCC: no static structure locals)           | afoe
// 26-12-13| 0.15| Inherited environment: zero bytes separate the strings too (start code)  | cla
// 26-12-13| 0.16| Interactive history, Tab completion, PROMPT expansion, PATH handling     | isa
// 26-12-30| 0.17| Interactive lines may hold UTF-8, one column per character              | cla
// 27-01-02| 0.18| Wildcards and Tab completion read OS-9000 directories too               | cla
// 27-01-02| 0.19| A pipeline waits for its programs in any order                          | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Syntax (one line):
//   cmd [args]            run a program or a procedure file
//   a ; b                 run one after the other
//   a &                   run in the background, print "+pid"
//   a ! b ! c or a | b    pipe the output of each into the next
//   cmd>f arg>f           whitespace before redirection is optional
//   <f >f >-f >+f         stdin; stdout create / overwrite / append
//   >>f >>-f >>+f         stderr (same modifiers)
//   >>>f <>f <>>>f        stdout+stderr; stdin+stdout; all three
//   "..." '...'           group words (quotes go to the program)
//   #nK ^n                memory / priority modifiers: accepted, ignored
//   * text                comment
//   -opts                 shell options (t/nt echo, x/nx abort on error, p/np/p=str prompt;
//                         e, l, v accepted)
// Built-ins: chd/cd, chx, echo, setenv, unsetenv, printenv, set, profile, w, wait, kill, ex,
//            exit/logout.
//
// Design:
//   - Command lookup: module directory, execution directory, PATH; a file there that is no
//     module (load error "bad module ID"), or a file in the data directory, is a procedure file
//     and runs in a child q9sh; a damaged module (bad CRC, header parity, fixups) is reported
//     (so chd and setenv in it do not reach the caller; profile does).
//   - The environment comes from the parent's argument block (lib/q9rt/q9param.c), found next to the
//     stack: the start code puts argv[0] right below the parameter area. The kernel is flat, so
//     the search may read a little past the block without harm.
//   - -x (abort on error) acts only when the input is not a terminal, i.e. in procedure files
//     and startup.
//   - No wildcards and no variable substitution.

#ifdef Q9SH_Q9_RUNTIME
#include "../../lib/q9rt/q9rt.h"
#include "../../include/q9io_abi.h"
#include "../../include/q9scf_options.h"
#include "../../include/q9utf8.h"
#include "../../kernel/core/module_format.h"
extern long q9_mkparam(char *buf, long size, char *prog, char *args, char **env, long envc);
typedef uint32_t q9sh_status_t;
#else
#include "q9os.h"
typedef long q9sh_status_t;
#endif

#define LINE_MAX        256         // longest command line
#define MAX_STAGES      8           // commands in one pipeline
#define MAX_ENV         24          // environment variables
#define ENV_LEN         96          // size of one "NAME=value" entry
#define PAR_MAX         2048        // size of the argument block for children
#define PROMPT_MAX      40          // size of the default prompt buffer
#define PROMPT_OUT_MAX  128         // size of the expanded prompt buffer
#define HIST_MAX        16          // command history entries
#define DIR_RECORD_CLASSIC 32       // OS-9 directory record: the last name character has bit 7 set
#define DIR_RECORD_OS9K 64          // OS-9000 directory record: a zero byte ends the name
#define DIR_NAME_CLASSIC 29         // name field of an OS-9 record
#define DIR_NAME_OS9K   43          // longest name in an OS-9000 record
#define TAB_NAME_MAX    (DIR_NAME_OS9K + 1) // buffer for one directory entry name
#ifdef __LP64__
#define TAB_MAX_MATCHES 48          // maximum Tab completion candidates listed
#define GLOB_MAX_MATCHES 120        // maximum wildcard matches expanded in one word
#else                               // the 32-bit ports have a small stack
#define TAB_MAX_MATCHES 34
#define GLOB_MAX_MATCHES 87
#endif
#define OPT_BUF         128         // size of the path options buffer
#define NUM_BUF         12          // buffer of put_num
#define NUM_LAST        11          // index of the terminating zero in NUM_BUF
#define MAX_REDIR       3           // redirections per command
#define STD_PATHS       3           // standard paths stdin, stdout, stderr
#define FORK_PATHS      3           // paths passed on to a child
#define NAME_SCAN_MAX   64          // longest program name in the argument block

#define PATH_STDIN      0
#define PATH_STDOUT     1
#define PATH_STDERR     2

#define REDIR_IN        1           // redirection mask: stdin
#define REDIR_OUT       2           // stdout
#define REDIR_ERR       4           // stderr
#define REDIR_OUTERR    6           // stdout and stderr

#if defined(Q9SH_Q9_RUNTIME) && defined(__LP64__)
#define Q9SH_FILE_ATTR  0x333       // native owner, group and public read/write
#else
#define Q9SH_FILE_ATTR  0x1b        // legacy owner and public read/write
#endif
#define PARAM_MARK      0xFC        // first byte of the argument block marker
#define PARAM_HDR       6           // marker size: mark, zero, 4-byte offset of the name
#define CHAR_CR         13          // line end
#define CHAR_QUOTE      39          // single quote

typedef struct {
    char line[LINE_MAX];
    char env[MAX_ENV][ENV_LEN];          // "NAME=value"
    char *envp[MAX_ENV];
    long nenv;
    char par[PAR_MAX];                   // argument block for children
    char prompt[PROMPT_MAX];
    char pname[LINE_MAX];                // path name buffer
    char argout[1024];                   // expanded argument line for stage()
    /* Parsing and interactive input never overlap. Reuse the wildcard
     * workspace so ReadLn does not consume the small 32-bit user stack. */
#ifdef Q9SH_Q9_RUNTIME
    union {
        struct q9_scf_preset edit;
        char glob_buf[GLOB_MAX_MATCHES][TAB_NAME_MAX];
    };
#else
    char glob_buf[GLOB_MAX_MATCHES][TAB_NAME_MAX];
#endif
    char cwd[LINE_MAX];                  // tracked current working directory
    char hist[HIST_MAX][LINE_MAX];       // interactive command history ring buffer
    long hist_count;                     // total stored history entries (<= HIST_MAX)
    long hist_head;                      // next write slot in hist[]
    int skip_lf;                         // ignore LF immediately following CR
    int echo;                            // -t
    int abort;                           // -x
    int tty;                             // input is a terminal
    int path_prompt;
    int del_forward;
    int term_dsr_ok;                     // terminal answered ANSI DSR size query
    int quit;                            // leave the input loop
    long status;                         // status of the last command
} Q9SH_State;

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
// Description:  Compares two zero-terminated strings.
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
// Function:     copy
// Description:  Copies a string with a size limit; the result is always zero-terminated.
// Parameter:    char *d                          target
//               char *s                          source
//               long max                         size of the target
// Return:       -
//-------------------------------------------------------------------------------------------------
static void copy(char *d, char *s, long max)
{
    long i;

    i = 0;
    while (s[i] != 0 && i < max - 1) {
        d[i] = s[i];
        i = i + 1;
    }
    d[i] = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     put
// Description:  Writes a text (without line end) to a path.
// Parameter:    long path                        path number
//               char *s                          text
// Return:       -
//-------------------------------------------------------------------------------------------------
static void put(long path, char *s)
{
    q9_write(path, s, len(s));
}

//-------------------------------------------------------------------------------------------------
// Function:     put_num
// Description:  Writes a decimal number (its absolute value) to a path.
// Parameter:    long path                        path number
//               long v                           number
// Return:       -
//-------------------------------------------------------------------------------------------------
static void put_num(long path, long v)
{
    char buf[NUM_BUF];
    long i;
    long d;

    i = NUM_LAST;
    buf[i] = 0;
    if (v < 0) {
        v = -v;
    }
    for (;;) {
        d = 0;
        while (v >= 10) {
            v = v - 10;
            d = d + 1;
        }
        i = i - 1;
        buf[i] = (char)('0' + v);
        v = d;
        if (v == 0 || i == 0) {
            break;
        }
    }
    put(path, buf + i);
}

//-------------------------------------------------------------------------------------------------
// Function:     put_error
// Description:  Writes a Q9 error as decimal group:number, each at least three digits.
// Parameter:    long path                        output path
//               long error                       packed group:number error value
// Return:       -
//-------------------------------------------------------------------------------------------------
#ifndef Q9SH_Q9_RUNTIME
static void put_error(long path, long error)
{
    unsigned long code = (unsigned long)error;
    unsigned long group = (code >> 16) & 0xFFFFUL;
    unsigned long number = code & 0xFFFFUL;

    if (group < 100UL) put(path, "0");
    if (group < 10UL) put(path, "0");
    put_num(path, (long)group);
    put(path, ":");
    if (number < 100UL) put(path, "0");
    if (number < 10UL) put(path, "0");
    put_num(path, (long)number);
}

//-------------------------------------------------------------------------------------------------
#endif
// Function:     put_cr
// Description:  Ends a line on a path (CR; the terminal file manager adds the line feed).
// Parameter:    long path                        path number
// Return:       -
//-------------------------------------------------------------------------------------------------
static void put_cr(long path)
{
    char cr[1];

    cr[0] = CHAR_CR;
    q9_writln(path, cr, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     complain
// Description:  Prints "q9sh: <what> <name> - error ggg:nnn" on the error path.
// Parameter:    char *what                       action
//               char *name                       object of the action
//               long err                         error number
// Return:       -
//-------------------------------------------------------------------------------------------------
static void complain(char *what, char *name, long err)
{
    put(PATH_STDERR, "q9sh: ");
    put(PATH_STDERR, what);
    put(PATH_STDERR, " ");
    put(PATH_STDERR, name);
#ifdef Q9SH_Q9_RUNTIME
    put(PATH_STDERR, " - ");
    q9_perr(PATH_STDERR, (uint32_t)err);
#else
    put(PATH_STDERR, " - error ");
    put_error(PATH_STDERR, err);
    put_cr(PATH_STDERR);
#endif
}

//-------------------------------------------------------------------------------------------------
// Function:     is_space
// Description:  Tests for blank or tab.
// Parameter:    char c                           character
// Return:       int                              1 for blank or tab, else 0
//-------------------------------------------------------------------------------------------------
static int is_space(char c)
{
    return (c == ' ' || c == '\t') ? 1 : 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     skip
// Description:  Skips blanks and tabs.
// Parameter:    char *p                          text
// Return:       char *                           first other character
//-------------------------------------------------------------------------------------------------
static char *skip(char *p)
{
    while (is_space(*p)) {
        p = p + 1;
    }
    return p;
}

//-------------------------------------------------------------------------------------------------
// Function:     word
// Description:  Cuts the next word out of the text (zero-terminates it); quoted parts belong to
//               the word.
// Parameter:    char *p                          start of the word
// Return:       char *                           address behind the word
//-------------------------------------------------------------------------------------------------
static char *word(char *p)
{
    char q;

    q = 0;
    while (*p != 0) {
        if (q != 0) {
            if (*p == q) {
                q = 0;
            }
        } else if (*p == '"' || *p == CHAR_QUOTE) {
            q = *p;
        } else if (is_space(*p)) {
            break;
        }
        p = p + 1;
    }
    if (*p != 0) {
        *p = 0;
        p = p + 1;
    }
    return p;
}

//=================================================================================================
// Environment
//=================================================================================================

//-------------------------------------------------------------------------------------------------
// Function:     env_find
// Description:  Looks up a variable.
// Parameter:    char *name                       variable name
// Return:       long                             index in st->env, or -1
//-------------------------------------------------------------------------------------------------
static long env_find(Q9SH_State *st, char *name)
{
    long i;
    long k;

    for (i = 0; i < st->nenv; i = i + 1) {
        k = 0;
        while (name[k] != 0 && st->env[i][k] == name[k]) {
            k = k + 1;
        }
        if (name[k] == 0 && st->env[i][k] == '=') {
            return i;
        }
    }
    return -1;
}

//-------------------------------------------------------------------------------------------------
// Function:     env_get
// Description:  Value of a variable.
// Parameter:    char *name                       variable name
// Return:       char *                           value, or 0 if not set
//-------------------------------------------------------------------------------------------------
static char *env_get(Q9SH_State *st, char *name)
{
    long i;

    i = env_find(st, name);
    if (i < 0) {
        return 0;
    }
    return st->env[i] + len(name) + 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     env_unset
// Description:  Removes a variable.
// Parameter:    char *name                       variable name
// Return:       -
//-------------------------------------------------------------------------------------------------
static void env_unset(Q9SH_State *st, char *name)
{
    long i;

    i = env_find(st, name);
    if (i < 0) {
        return;
    }
    st->nenv = st->nenv - 1;
    while (i < st->nenv) {
        copy(st->env[i], st->env[i + 1], ENV_LEN);
        i = i + 1;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     env_set
// Description:  Sets a variable.
// Parameter:    char *name                       variable name
//               char *val                        value
// Return:       -
//-------------------------------------------------------------------------------------------------
static char *unquote(char *s)
{
    long n;

    n = len(s);
    if (n >= 2 && ((s[0] == '"' && s[n - 1] == '"') ||
                   (s[0] == CHAR_QUOTE && s[n - 1] == CHAR_QUOTE))) {
        s[n - 1] = 0;
        return s + 1;
    }
    return s;
}

static void env_set(Q9SH_State *st, char *name, char *val)
{
    long i;
    long n;

    val = unquote(val);
    env_unset(st, name);
    if (st->nenv == MAX_ENV || len(name) + len(val) + 2 > ENV_LEN) {
        complain("can't setenv", name, 0);
        return;
    }
    i = st->nenv;
    copy(st->env[i], name, ENV_LEN);
    n = len(st->env[i]);
    st->env[i][n] = '=';
    copy(st->env[i] + n + 1, val, ENV_LEN - n - 1);
    st->nenv = st->nenv + 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     env_add
// Description:  Takes over one "NAME=value" string from the parent.
// Parameter:    char *s                          string (not terminated)
//               long n                           its length
// Return:       -
//-------------------------------------------------------------------------------------------------
static void env_add(Q9SH_State *st, char *s, long n)
{
    if (st->nenv == MAX_ENV || n >= ENV_LEN || n == 0) {
        return;
    }
    copy(st->env[st->nenv], s, n + 1);
    st->env[st->nenv][n] = 0;
    st->nenv = st->nenv + 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     env_inherit
// Description:  Reads the environment from the own argument block. Looks for the block marker
//               PARAM_MARK, 0, L (4 bytes), where L is the offset of the program name from the
//               block start and the name there (its last path component) is argv[0]. The
//               environment lies between the end of the command line and the marker,
//               separated by blanks or zero bytes.
// Parameter:    char *name                       argv[0]; the start code keeps it right below
//                                                the parameter area
// Return:       -
//-------------------------------------------------------------------------------------------------
static void env_inherit(Q9SH_State *st, char *name)
{
    unsigned char *p;
    unsigned char *s;
    unsigned char *e;
    unsigned char *t;
    long off;
    long i;
    long k;

    p = (unsigned char *)name;
    for (i = 0; i < PAR_MAX; i = i + 1) {
        t = p + i;
        if (t[0] != PARAM_MARK || t[1] != 0) {
            continue;
        }
        off = ((long)t[2] << 24) | ((long)t[3] << 16) |
              ((long)t[4] << 8) | (long)t[5];
        if (off <= 0 || off > PAR_MAX) {
            continue;
        }
        // the name there may be a path (a shell passes what it ran)
        e = t + PARAM_HDR;
        k = 0;
        while (e[k] != 0 && k < NAME_SCAN_MAX) {
            if (e[k] == '/') {
                e = e + k + 1;
                k = -1;
            }
            k = k + 1;
        }
        if (e[k] != 0) {
            continue;
        }
        k = 0;
        while (name[k] != 0 && e[k] == (unsigned char)name[k]) {
            k = k + 1;
        }
        if (name[k] != 0 || e[k] != 0) {
            continue;
        }
        s = t + PARAM_HDR - off;        // block start
        if (s < p) {
            continue;
        }
        // end of the command line: "args\0\r" or "\r" (the start code may have turned the CR
        // into a zero byte)
        while (s < t && *s != CHAR_CR && *s != 0) {
            s = s + 1;
        }
        while (s < t && (*s == CHAR_CR || *s == 0)) {
            s = s + 1;
        }
        // the strings are separated by blanks; the start code of the C library may already have
        // put a zero byte in front of every string, and zero bytes pad up to the marker
        while (s < t) {
            while (s < t && (*s == ' ' || *s == 0)) {
                s = s + 1;
            }
            e = s;
            while (e < t && *e != ' ' && *e != 0) {
                e = e + 1;
            }
            if (e > s) {
                env_add(st, (char *)s, (long)(e - s));
            }
            s = e;
        }
        return;
    }
}

//=================================================================================================
// Redirection
//=================================================================================================

//-------------------------------------------------------------------------------------------------
// Function:     open_target
// Description:  Opens the file of one redirection.
// Parameter:    char *name                       path name
//               int in                           stdin is among the targets
//               int out                          stdout or stderr is among the targets
//               char how                         0 create, '-' overwrite, '+' append
// Return:       long                             path number or -(error number)
//-------------------------------------------------------------------------------------------------
static long open_target(Q9SH_State *st, char *name, int in, int out, char how)
{
    long p;

    // Only an exact standard-path token in a redirection borrows a path.
    // The caller closes the duplicate after applying the redirection.
    if (!how && name[0] == '/' && name[1] >= '0' && name[1] <= '2' && !name[2])
        return q9_dup(name[1] - '0');
    if (in != 0 && out == 0) {
        return q9_open(name, Q9_READ);
    }
    if (in != 0) {
        return q9_open(name, Q9_UPDATE);
    }
    if (how == '+') {
        p = q9_open(name, Q9_UPDATE);
        if (p >= 0) {
            // A seek past the end extends a disk file, so read up to the end instead (fine for
            // terminal devices too: they end at once or are not opened for update).
            while (q9_read(p, st->pname, LINE_MAX) > 0) {
                // skip the contents
            }
            return p;
        }
        if (p != -(long)Q9_ERR_PNNF) {
            return p;
        }
    } else if (how == '-') {
        p = q9_create(name, Q9_WRITE, Q9SH_FILE_ATTR);
        if (p != -(long)Q9_ERR_CEF) {
            return p;
        }
        q9_delete(name, Q9_WRITE);
    }
    return q9_create(name, Q9_WRITE, Q9SH_FILE_ATTR);
}

//-------------------------------------------------------------------------------------------------
// Function:     take_path
// Description:  Makes a standard path refer to path p (p stays open).
// Parameter:    long which                       standard path number
//               long p                           path to use
//               long *saved                      receives a copy of the old path (for restore)
// Return:       -
//-------------------------------------------------------------------------------------------------
static void take_path(long which, long p, long *saved)
{
    *saved = q9_dup(which);
    q9_close(which);
    q9_dup(p);                          // lowest free number = which
}

//-------------------------------------------------------------------------------------------------
// Function:     restore
// Description:  Undoes a redirection made by take_path.
// Parameter:    long which                       standard path number
//               long saved                       copy of the old path, or -1
// Return:       -
//-------------------------------------------------------------------------------------------------
static void restore(long which, long saved)
{
    if (saved >= 0) {
        q9_close(which);
        q9_dup(saved);
        q9_close(saved);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     redir_word
// Description:  Decodes a redirection word.
// Parameter:    char *w                          word starting with '<' or '>'
//               long *mask                       receives REDIR_IN/REDIR_OUT/REDIR_ERR bits
//               char *how                        receives 0, '-' or '+'
// Return:       char *                           path name inside the word, or 0 if it is no
//                                                redirection
//-------------------------------------------------------------------------------------------------
static char *redir_word(char *w, long *mask, char *how)
{
    long n;

    *mask = 0;
    *how = 0;
    if (*w == '<') {
        *mask = REDIR_IN;
        w = w + 1;
    }
    n = 0;
    while (*w == '>') {
        n = n + 1;
        w = w + 1;
    }
    if (n == 1) {
        *mask = *mask | REDIR_OUT;
    } else if (n == 2) {
        *mask = *mask | REDIR_ERR;
    } else if (n == 3) {
        *mask = *mask | REDIR_OUTERR;
    } else if (n != 0) {
        return 0;
    }
    if (*w == '-' || *w == '+') {
        *how = *w;
        w = w + 1;
    }
    if (*w == 0) {
        return 0;
    }
    return w;
}

//=================================================================================================
// Running programs
//=================================================================================================

//-------------------------------------------------------------------------------------------------
// Function:     fork_it
// Description:  Starts a module with argument block and environment (Q$Fork).
// Parameter:    char *mod                        module name
//               char *args                       arguments
// Return:       long                             process ID, or -(error number)
//-------------------------------------------------------------------------------------------------
static long fork_it(Q9SH_State *st, char *mod, char *args)
{
    long n;
    long i;

    for (i = 0; i < st->nenv; i = i + 1) {
        st->envp[i] = st->env[i];
    }
#ifdef Q9SH_Q9_RUNTIME
    n = q9_mkparam(st->par, PAR_MAX, mod, args, st->envp, st->nenv);
    if (n > 0 && (q9_strieq(mod, "q9sh") || n <= 1024 || sizeof(void *) > 4)) {
        return q9_fork(mod, st->par, (uint32_t)n, FORK_PATHS);
    }
    if (q9_strieq(mod, "q9sh")) {
        return -(long)Q9_ERR_BNAM;
    }
    return q9_fork(mod, args, q9_strlen(args) + 1U, FORK_PATHS);
#else
    n = q9_mkparam(st->par, PAR_MAX, mod, args, st->envp, st->nenv);
    if (n < 0)
        return -(long)Q9_ERR_BNAM;
    return q9_fork(mod, st->par, n, FORK_PATHS);
#endif
}

//-------------------------------------------------------------------------------------------------
// Function:     base_name
// Description:  Last component of a path.
// Parameter:    char *s                          path name
// Return:       char *                           start of the last component
//-------------------------------------------------------------------------------------------------
static char *base_name(char *s)
{
    char *b;

    b = s;
    while (*s != 0) {
        if (*s == '/') {
            b = s + 1;
        }
        s = s + 1;
    }
    return b;
}

//-------------------------------------------------------------------------------------------------
// Function:     run_proc
// Description:  Runs an open procedure file in a child q9sh.
// Parameter:    long path                        the open file (closed here)
// Return:       long                             process ID, or -(error number)
//-------------------------------------------------------------------------------------------------
static long run_proc(Q9SH_State *st, long path, char *name, char *args)
{
    long saved;
    long pid;

#ifdef Q9SH_Q9_RUNTIME
    /* A rejected binary must never be fed back to the shell as a script.
       Inspect only seekable files. All Q9 revision 2 headers have the
       little-endian revision immediately after the CPU sync word. */
    if (q9_seek(path, 0) == 0) {
        uint8_t prefix[4];
        int32_t n = q9_read(path, prefix, sizeof(prefix));
        int32_t error = q9_seek(path, 0);
        if (n > 0 && q9_module_revision_valid(prefix, (size_t)n))
            error = -Q9_ERR_BMID;
        if (error < 0) {
            q9_close(path);
            return error;
        }
    }
#endif
    if (args[0] == '-' && args[1] == '?' && args[2] == 0) {
        put(PATH_STDOUT, "Usage: ");
        put(PATH_STDOUT, name);
        put(PATH_STDOUT, "  (shell procedure)");
        put_cr(PATH_STDOUT);
        q9_close(path);
        st->status = 0;
        return 0;
    }
    take_path(PATH_STDIN, path, &saved);
    q9_close(path);
    pid = fork_it(st, "q9sh", "");
    restore(PATH_STDIN, saved);
    return pid;
}

//-------------------------------------------------------------------------------------------------
// Function:     try_load
// Description:  Loads a module file; a file that is no module (Q9_ERR_BMID) is opened as a
//               procedure file. Other load errors (a damaged module) are returned as they are, so
//               that the shell reports them instead of running module bytes as commands.
// Parameter:    char *file                       path name
//               long mode                        Q9_EXEC (execution directory) or Q9_READ
//               long *proc                       receives the open procedure file, or -1
// Return:       long                             module address (>= 0) or -(error number)
//-------------------------------------------------------------------------------------------------
static long try_load(char *file, long mode, long *proc)
{
    long mod;
    long p;

    *proc = -1;
#ifdef Q9SH_Q9_RUNTIME
    {
        const void *head = 0;
        int32_t err = q9_load_module(file, (uint32_t)mode, &head);
        mod = err < 0 ? err : (long)(uintptr_t)head;
    }
#else
    mod = q9_load(file, mode);
#endif
    if (mod != -(long)Q9_ERR_BMID) {          // a module, not found, or a damaged module
        return mod;
    }
    p = q9_open(file, mode | Q9_READ);
    if (p >= 0) {
        *proc = p;
    }
    return mod;
}

//-------------------------------------------------------------------------------------------------
// Function:     start
// Description:  Runs a command: module in memory, execution directory, PATH, then the data
//               directory. A file that is no module is a procedure file; a damaged module is
//               reported with the loader's error.
// Parameter:    char *name                       command name or path
//               char *args                       arguments
// Return:       long                             process ID, or -(error number)
//-------------------------------------------------------------------------------------------------
static long start(Q9SH_State *st, char *name, char *args)
{
    long pid;
    long mod;
    long proc;
    long err;
    char *path;
    char *d;
    long n;

    // Q$Fork itself loads from the execution directory: a missing file gives QErr$PNNF, a file
    // that is no module another error
    pid = fork_it(st, base_name(name), args);
    if (pid >= 0 || pid == -(long)Q9_ERR_MEMFUL) {
        return pid;
    }
    // execution directory (or the path as given)
    mod = try_load(name, (*name == '/') ? Q9_READ : Q9_EXEC, &proc);
    err = mod;
    // PATH
    path = env_get(st, "PATH");
#ifdef Q9SH_Q9_RUNTIME
    if (!path) path = "/dd/CMDS:/dd/scripts";
#endif
    while (mod == -(long)Q9_ERR_PNNF && proc < 0 && path != 0 && *path != 0 &&
           *name != '/') {
        while (*path == ':') {
            path = path + 1;
        }
        if (*path == 0) {
            break;
        }
        n = 0;
        while (*path != 0 && *path != ':' && n < LINE_MAX - 2) {
            st->pname[n] = *path;
            n = n + 1;
            path = path + 1;
        }
        if (*path == ':') {
            path = path + 1;
        }
        while (n > 1 && st->pname[n - 1] == '/') {
            n = n - 1;
        }
        if (n > 0 && st->pname[n - 1] != '/') {
            st->pname[n] = '/';
            n = n + 1;
        }
        copy(st->pname + n, name, LINE_MAX - n);
        mod = try_load(st->pname, Q9_READ, &proc);
    }
    // data directory: a file that is no module is a procedure file; a module there is treated
    // like one given by path (a damaged module is reported, not run as a script)
    if (mod == -(long)Q9_ERR_PNNF && proc < 0 && *name != '/') {
        mod = try_load(name, Q9_READ, &proc);
    }
    if (mod >= 0) {
#ifdef Q9SH_Q9_RUNTIME
        /* Load returns the validated header. A copied file can have a
         * different leaf name from its resident module directory entry. */
        d = (char *)(uintptr_t)mod;
        d += q9a_read32((const uint8_t *)d + 12);
#else
        d = base_name(name);
#endif
        pid = fork_it(st, d, args);
#ifdef Q9SH_Q9_RUNTIME
        q9_unlink((const void *)(uintptr_t)mod);
#else
        q9_unlink(mod);
#endif
        return pid;
    }
    // procedure file: a file that is no module (try_load opened it)
    if (proc >= 0) {
        return run_proc(st, proc, name, args);
    }
    if (err == -(long)Q9_ERR_PNNF && pid != -(long)Q9_ERR_MNF && pid != -(long)Q9_ERR_PNNF) {
        return pid;
    }
    return (err == -(long)Q9_ERR_PNNF) ? mod : err;
}

//-------------------------------------------------------------------------------------------------
// Function:     wait_for
// Description:  Waits until all given children have ended, in any order. The status of the last
//               one goes to st->status. Other children that end meanwhile are ignored.
// Parameter:    long *pids                       process IDs, entries <= 0 are skipped; cleared
//               long n                           number of entries
// Return:       -
//-------------------------------------------------------------------------------------------------
static void wait_for(Q9SH_State *st, long *pids, long n)
{
    long got;
    long i;
    long left;
    q9sh_status_t child_status;

    left = 0;
    for (i = 0; i < n; i = i + 1) {
        if (pids[i] > 0) left = left + 1;
    }
    while (left > 0) {
        child_status = 0;
        got = q9_wait(&child_status);
        if (got < 0) {
            return;
        }
        for (i = 0; i < n; i = i + 1) {
            if (got > 0 && got == pids[i]) {
                pids[i] = 0;
                left = left - 1;
                if (i == n - 1) {
                    st->status = child_status & 0xffff;
                }
            }
        }
    }
}

//=================================================================================================
// Built-ins
//=================================================================================================

//-------------------------------------------------------------------------------------------------
// Function:     set_opts
// Description:  Applies shell options ("t", "nx", "p=str", with or without "-").
// Parameter:    char *p                          option words (modified)
// Return:       -
//-------------------------------------------------------------------------------------------------
static void set_opts(Q9SH_State *st, char *p)
{
    char *w;
    int no;

    for (;;) {
        p = skip(p);
        if (*p == 0) {
            return;
        }
        w = p;
        p = word(p);
        if (*w == '-') {
            w = w + 1;
        }
        no = 0;
        if (*w == 'n') {
            no = 1;
            w = w + 1;
        }
        if (*w == 't') {
            st->echo = !no;
        } else if (*w == 'x') {
            st->abort = !no;
        } else if (*w == 'p') {
            if (no != 0) {
                st->prompt[0] = 0;
            } else if (w[1] == '=') {
                w = w + 2;
                if (*w == '"') {
                    w = w + 1;
                    if (len(w) > 0 && w[len(w) - 1] == '"') {
                        w[len(w) - 1] = 0;
                    }
                }
                copy(st->prompt, w, PROMPT_MAX);
            } else {
                copy(st->prompt, "$ ", PROMPT_MAX);
            }
        }
        // e, l, v: accepted without effect
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     echo_out
// Description:  Prints the arguments without their quote characters.
// Parameter:    char *s                          arguments
// Return:       -
//-------------------------------------------------------------------------------------------------
static void echo_out(char *s)
{
    char c[1];

    while (*s != 0) {
        if (*s != '"' && *s != CHAR_QUOTE) {
            c[0] = *s;
            q9_write(PATH_STDOUT, c, 1);
        }
        s = s + 1;
    }
    put_cr(PATH_STDOUT);
}

static void run_input(Q9SH_State *st, long path);
static void cwd_refresh(Q9SH_State *st);
static void cwd_update(Q9SH_State *st, char *arg);
static char *hist_get(Q9SH_State *st, long index);
static int same_ieq(char *a, char *b);
static char lower_ch(char c);
static char *host_name(Q9SH_State *st);
static void term_resize(Q9SH_State *st, int verbose);
#ifdef Q9SH_Q9_RUNTIME
#include "setup.h"
#endif

static int builtin_usage(char *name)
{
    char *usage = 0;
    if (same_ieq(name,"chd") || same_ieq(name,"cd")) usage = "[directory]";
    else if (same_ieq(name,"chx")) usage = "directory";
    else if (same_ieq(name,"echo")) usage = "[text ...]";
    else if (same_ieq(name,"setenv")) usage = "name value";
    else if (same_ieq(name,"unsetenv") || same_ieq(name,"unset")) usage = "name";
    else if (same_ieq(name,"set")) usage = "[name=value | option]";
    else if (same_ieq(name,"kill")) usage = "pid";
    else if (same_ieq(name,"profile")) usage = "file";
    else if (same_ieq(name,"ex")) usage = "command [arguments]";
#ifdef Q9SH_Q9_RUNTIME
    else if (same_ieq(name,"setup")) usage = "[path|simple|delete|erase|+HHMM|-HHMM|save|reset]";
#endif
    else if (same_ieq(name,"help") || same_ieq(name,"ver") || same_ieq(name,"env") ||
             same_ieq(name,"printenv") || same_ieq(name,"history") || same_ieq(name,"w") ||
             same_ieq(name,"wait") || same_ieq(name,"resize") || same_ieq(name,"exit") ||
             same_ieq(name,"logout")) usage = "";
    if (!usage) return 0;
    put(PATH_STDOUT,"Usage: ");
    put(PATH_STDOUT,name);
    if (*usage) { put(PATH_STDOUT," "); put(PATH_STDOUT,usage); }
    put_cr(PATH_STDOUT);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     builtin
// Description:  Runs a built-in command.
// Parameter:    char *name                       command name
//               char *args                       arguments (modified)
// Return:       int                              1 if name was a built-in, else 0
//-------------------------------------------------------------------------------------------------
static int builtin(Q9SH_State *st, char *name, char *args)
{
    long e;
    long i;
    q9sh_status_t wait_status = 0;
    char *v;

    st->status = 0;
    if (same_ieq(args, "-?") && builtin_usage(name)) return 1;
    if (same_ieq(name, "chd") || same_ieq(name, "cd")) {
        if (*args == 0) {
            v = env_get(st, "HOME");
            args = (v != 0) ? v : "/dd";
        }
        e = q9_chgdir(args, Q9_UPDATE);
        if (e < 0) {
            complain("can't chd to", args, -e);
            st->status = -e;
        } else {
            cwd_update(st, args);
        }
    } else if (same_ieq(name, "chx")) {
        if (*args != 0) {
            e = q9_chgdir(args, Q9_EXEC);
            if (e < 0) {
                complain("can't chx to", args, -e);
                st->status = -e;
            }
        }
    } else if (same_ieq(name, "exit") || same_ieq(name, "logout")) {
        q9_exit(0);
    } else if (same_ieq(name, "echo")) {
        echo_out(args);
    } else if (same_ieq(name, "setenv")) {
        v = word(args);
        env_set(st, args, skip(v));
    } else if (same_ieq(name, "unsetenv")) {
        word(args);
        env_unset(st, args);
    } else if (same_ieq(name, "printenv") || same_ieq(name, "env")) {
        for (i = 0; i < st->nenv; i = i + 1) {
            put(PATH_STDOUT, st->env[i]);
            put_cr(PATH_STDOUT);
        }
    } else if (same_ieq(name, "unset")) {
        word(args);
        env_unset(st, args);
    } else if (same_ieq(name, "set")) {
        char *eq;
        if (*args == 0) {
            for (i = 0; i < st->nenv; i = i + 1) {
                put(PATH_STDOUT, st->env[i]);
                put_cr(PATH_STDOUT);
            }
        } else {
            eq = args;
            while (*eq != 0 && *eq != '=') eq = eq + 1;
            if (*eq == '=') {
                *eq = 0;
                env_set(st, args, eq + 1);
            } else {
                set_opts(st, args);
            }
        }
    } else if (same_ieq(name, "history")) {
        for (i = 0; i < st->hist_count; i = i + 1) {
            put(PATH_STDOUT, "  ");
            put_num(PATH_STDOUT, i + 1);
            put(PATH_STDOUT, "  ");
            put(PATH_STDOUT, hist_get(st, i));
            put_cr(PATH_STDOUT);
        }
#ifdef Q9SH_Q9_RUNTIME
    } else if (same_ieq(name, "setup")) {
        st->status = setup_command(st,args);
#endif
    } else if (same_ieq(name, "resize")) {
        term_resize(st, 1);
    } else if (same_ieq(name, "help")) {
        put(PATH_STDOUT, "Q9 shell: help ver chd chx set unset env history resize wait kill exit");
#ifdef Q9SH_Q9_RUNTIME
        put(PATH_STDOUT, " setup");
#endif
        put_cr(PATH_STDOUT);
    } else if (same_ieq(name, "ver")) {
        put(PATH_STDOUT, "Q9-OS q9sh (shared shell)");
        put_cr(PATH_STDOUT);
    } else if (*name == '-') {
        set_opts(st, name);
        set_opts(st, args);
    } else if (same_ieq(name, "profile")) {
        word(args);
        e = q9_open(args, Q9_READ);
        if (e < 0) {
            complain("can't open", args, -e);
            st->status = -e;
        } else {
            run_input(st, e);
            q9_close(e);
            st->quit = 0;
        }
    } else if (same_ieq(name, "w")) {
        e = q9_wait(&wait_status);
    } else if (same_ieq(name, "wait")) {
        while (q9_wait(&wait_status) > 0) {
            // all children
        }
    } else if (same_ieq(name, "kill")) {
        e = 0;
        v = args;
        while (*v >= '0' && *v <= '9') {
            e = e * 10 + (*v - '0');
            v = v + 1;
        }
        e = q9_send(e, 0);
        if (e < 0) {
            complain("can't kill", args, -e);
            st->status = -e;
        }
    } else {
        return 0;
    }
    return 1;
}

//=================================================================================================
// Command lines
//=================================================================================================

//-------------------------------------------------------------------------------------------------
// Function:     separate_redirections
// Description:  Make attached redirections separate words before tokenizing a stage.
//               Keep quoted text and operators such as <>>> together. The input
//               fits LINE_MAX, and each supported redirect adds at most one byte.
//-------------------------------------------------------------------------------------------------
static void separate_redirections(char *dst, char *text)
{
    char *p;
    char q;
    long added;

    q = 0;
    added = 0;
    for (p = text; *p != 0; p = p + 1) {
        if (q != 0) {
            if (*p == q) {
                q = 0;
            }
        } else if (*p == '"' || *p == CHAR_QUOTE) {
            q = *p;
        } else if ((*p == '<' || *p == '>') && p != text && !is_space(p[-1]) &&
                   p[-1] != '<' && p[-1] != '>' && added < MAX_REDIR) {
            *dst++ = ' ';
            added = added + 1;
        }
        *dst++ = *p;
    }
    *dst = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     glob_match
// Description:  Case-insensitive wildcard match ('*' = 0..n chars, '?' = 1 char).
//-------------------------------------------------------------------------------------------------
static int glob_match(char *pat, char *str)
{
    char *star_p = 0;
    char *star_s = 0;

    while (*str != 0) {
        if (*pat == '*') {
            star_p = pat;
            pat = pat + 1;
            star_s = str;
        } else if (*pat == '?' || lower_ch(*pat) == lower_ch(*str)) {
            pat = pat + 1;
            str = str + 1;
        } else if (star_p != 0) {
            pat = star_p + 1;
            star_s = star_s + 1;
            str = star_s;
        } else {
            return 0;
        }
    }
    while (*pat == '*') {
        pat = pat + 1;
    }
    return (*pat == 0) ? 1 : 0;
}

static int has_unquoted_glob(char *w)
{
    char q = 0;

    if (w[0] == '-') {
        return 0;                       // do not glob options such as "-?"
    }
    while (*w != 0) {
        if (q != 0) {
            if (*w == q) q = 0;
        } else if (*w == '"' || *w == CHAR_QUOTE) {
            q = *w;
        } else if (*w == '*' || *w == '?') {
            return 1;
        }
        w = w + 1;
    }
    return 0;
}

static void expand_vars_word(Q9SH_State *st, char *w, char *out, long max)
{
    long o = 0;
    char q = 0;
    char vname[32];
    long k;
    char *v;

    while (*w != 0 && o < max - 1) {
        if (q == CHAR_QUOTE) {
            if (*w == CHAR_QUOTE) q = 0;
            out[o] = *w;
            o = o + 1;
            w = w + 1;
            continue;
        }
        if (*w == CHAR_QUOTE && q == 0) {
            q = CHAR_QUOTE;
            out[o] = *w;
            o = o + 1;
            w = w + 1;
            continue;
        }
        if (*w == '"') {
            q = (q == '"') ? 0 : '"';
            out[o] = *w;
            o = o + 1;
            w = w + 1;
            continue;
        }
        if (*w == '$' && ((w[1] >= 'A' && w[1] <= 'Z') ||
                          (w[1] >= 'a' && w[1] <= 'z') || w[1] == '_')) {
            w = w + 1;
            k = 0;
            while (((*w >= 'A' && *w <= 'Z') || (*w >= 'a' && *w <= 'z') ||
                    (*w >= '0' && *w <= '9') || *w == '_') && k < 31) {
                vname[k] = *w;
                k = k + 1;
                w = w + 1;
            }
            vname[k] = 0;
            if (same(vname, "PWD")) {
                cwd_refresh(st);
                v = st->cwd;
            } else if (same(vname, "HOSTNAME") || same(vname, "HOST")) {
                v = host_name(st);
            } else {
                v = env_get(st, vname);
            }
            if (v != 0) {
                while (*v != 0 && o < max - 1) {
                    out[o] = *v;
                    o = o + 1;
                    v = v + 1;
                }
            }
            continue;
        }
        out[o] = *w;
        o = o + 1;
        w = w + 1;
    }
    out[o] = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     read_dir_name
// Description:  Reads the next name of an open directory, in the OS-9 or the OS-9000 format. Free
//               records are skipped. The first record (always "." or "..") tells the format: only
//               an OS-9 name ends with bit 7.
// Parameter:    long fd                          directory opened for reading
//               long *record                     record size, 0 before the first call
//               char *name                       receives the name (TAB_NAME_MAX bytes)
// Return:       int                              1, or 0 at the end or on an error
//-------------------------------------------------------------------------------------------------
static int read_dir_name(long fd, long *record, char *name)
{
    unsigned char raw[DIR_RECORD_OS9K];
    long n;
    long i;

    for (;;) {
        if (*record == 0) {
            if (q9_read(fd, (char *)raw, DIR_RECORD_CLASSIC) != DIR_RECORD_CLASSIC) return 0;
            *record = DIR_RECORD_CLASSIC;
            for (i = 0; i < DIR_NAME_CLASSIC && raw[i] != 0 && (raw[i] & 0x80U) == 0U; i = i + 1) {
            }
            if (i > 0 && i < DIR_NAME_CLASSIC && raw[i] == 0) {
                *record = DIR_RECORD_OS9K;
                n = DIR_RECORD_OS9K - DIR_RECORD_CLASSIC;
                if (q9_read(fd, (char *)raw + DIR_RECORD_CLASSIC, n) != n) return 0;
            }
        } else if (q9_read(fd, (char *)raw, *record) != *record) {
            return 0;
        }
        n = 0;
        if (*record == DIR_RECORD_OS9K) {
            while (n < DIR_NAME_OS9K && raw[n] != 0) {
                name[n] = (char)raw[n];
                n = n + 1;
            }
        } else if (raw[0] != 0) {
            while (n < DIR_NAME_CLASSIC && raw[n] != 0) {
                name[n] = (char)(raw[n] & 0x7FU);
                n = n + 1;
                if ((raw[n - 1] & 0x80U) != 0U) break;
            }
        }
        name[n] = 0;
        for (i = 0; i < n; i = i + 1) {
            unsigned char c = (unsigned char)name[i];
            if (c < 32U || c == '/' || c == 127U) break;
        }
        if (n > 0 && i == n) return 1;
    }
}

static long expand_glob_word(Q9SH_State *st, char *w, char *out, long *pos, long max)
{
    char dir_part[LINE_MAX];
    char open_dir[LINE_MAX];
    char *pat;
    long slash = -1;
    long nmatch = 0;
    long fd;
    long record = 0;
    char name[TAB_NAME_MAX];
    long i;
    long k;

    for (i = 0; w[i] != 0; i = i + 1) {
        if (w[i] == '/') slash = i;
    }
    if (slash >= 0) {
        for (i = 0; i <= slash && i < LINE_MAX - 1; i = i + 1) {
            dir_part[i] = w[i];
        }
        dir_part[i] = 0;
        copy(open_dir, dir_part, LINE_MAX);
        if (len(open_dir) > 1 && open_dir[len(open_dir) - 1] == '/') {
            open_dir[len(open_dir) - 1] = 0;
        }
        pat = w + slash + 1;
    } else {
        dir_part[0] = 0;
        copy(open_dir, ".", LINE_MAX);
        pat = w;
    }

    fd = q9_open(open_dir, Q9_DIR | Q9_READ);
    if (fd < 0) {
        return 0;
    }
    while (read_dir_name(fd, &record, name) != 0) {
        if (name[0] == '.' && pat[0] != '.') continue;
        if (same(name, ".") || same(name, "..")) continue;
        if (glob_match(pat, name) && nmatch < GLOB_MAX_MATCHES) {
            long at = nmatch;
            while (at > 0) {
                long m = 0;
                while (st->glob_buf[at - 1][m] != 0 && name[m] != 0 &&
                       lower_ch(st->glob_buf[at - 1][m]) == lower_ch(name[m])) {
                    m = m + 1;
                }
                if (lower_ch(st->glob_buf[at - 1][m]) <= lower_ch(name[m])) break;
                copy(st->glob_buf[at], st->glob_buf[at - 1], TAB_NAME_MAX);
                at = at - 1;
            }
            copy(st->glob_buf[at], name, TAB_NAME_MAX);
            nmatch = nmatch + 1;
        }
    }
    q9_close(fd);

    for (i = 0; i < nmatch; i = i + 1) {
        if (*pos > 0 && *pos < max - 1) {
            out[*pos] = ' ';
            *pos = *pos + 1;
        }
        for (k = 0; dir_part[k] != 0 && *pos < max - 1; k = k + 1) {
            out[*pos] = dir_part[k];
            *pos = *pos + 1;
        }
        for (k = 0; st->glob_buf[i][k] != 0 && *pos < max - 1; k = k + 1) {
            out[*pos] = st->glob_buf[i][k];
            *pos = *pos + 1;
        }
    }
    out[*pos] = 0;
    return nmatch;
}

//-------------------------------------------------------------------------------------------------
// Function:     stage
// Description:  Runs one command of a pipeline with its redirections.
// Parameter:    char *text                       command with arguments and redirections
//                                                (modified)
//               long in                          pipe path for stdin, or -1
//               long out                         pipe path for stdout, or -1
// Return:       long                             process ID, 0 for a built-in, or -(error)
//-------------------------------------------------------------------------------------------------
static long stage(Q9SH_State *st, char *text, long in, long out)
{
    char *p;
    char *name;
    char *args;
    char *w;
    char *rname[MAX_REDIR];
    long rmask[MAX_REDIR];
    char rhow[MAX_REDIR];
    long nred;
    long mask;
    char how;
    long saved[STD_PATHS];
    long s0;
    long s1;
    long pid;
    long e;
    long f;
    long i;
    long k;
    long argpos;
    int ex;
    int raw_args;
    char words[LINE_MAX + MAX_REDIR];
    char expanded[LINE_MAX];

    nred = 0;
    separate_redirections(words, text);
    p = skip(words);
    name = p;
    p = word(p);
    if (*name == 0) {
        return 0;
    }
    ex = 0;
    p = skip(p);
    if (same_ieq(name, "ex") && !(p[0]=='-' && p[1]=='?' &&
        (!p[2] || p[2]==' ' || p[2]=='\t'))) {
        ex = 1;
        name = p;
        p = word(p);
    }
    raw_args = (same_ieq(name, "set") || same_ieq(name, "setenv") ||
                same_ieq(name, "unset") || same_ieq(name, "unsetenv")) ? 1 : 0;
    // separate redirections and modifiers from the arguments, expanding $VAR and wildcards
    args = st->argout;
    argpos = 0;
    st->argout[0] = 0;
    while (*p != 0) {
        p = skip(p);
        w = p;
        p = word(p);
        if ((w[0] == '<' || w[0] == '>') &&
            redir_word(w, &mask, &how) != 0 && nred < MAX_REDIR) {
            rname[nred] = redir_word(w, &rmask[nred], &rhow[nred]);
            nred = nred + 1;
        } else if (w[0] == '#' || w[0] == '^') {
            // memory size / priority: ignored
        } else if (*w != 0) {
            char *cur = w;
            if (!raw_args) {
                expand_vars_word(st, w, expanded, LINE_MAX);
                cur = expanded;
            }
            if (!raw_args && !same_ieq(cur, "-?") && has_unquoted_glob(cur) &&
                expand_glob_word(st, cur, st->argout, &argpos, (long)sizeof(st->argout)) > 0) {
                // expanded into st->argout
            } else {
                if (argpos > 0 && argpos < (long)sizeof(st->argout) - 1) {
                    st->argout[argpos] = ' ';
                    argpos = argpos + 1;
                }
                for (i = 0; cur[i] != 0 && argpos < (long)sizeof(st->argout) - 1; i = i + 1) {
                    st->argout[argpos] = cur[i];
                    argpos = argpos + 1;
                }
                st->argout[argpos] = 0;
            }
        }
    }

    s0 = -1;
    s1 = -1;
    saved[PATH_STDIN] = -1;
    saved[PATH_STDOUT] = -1;
    saved[PATH_STDERR] = -1;
    if (in >= 0) {
        take_path(PATH_STDIN, in, &s0);
    }
    if (out >= 0) {
        take_path(PATH_STDOUT, out, &s1);
    }
    e = 0;
    for (k = 0; k < nred && e == 0; k = k + 1) {
        f = open_target(st, rname[k], (int)(rmask[k] & REDIR_IN), (int)(rmask[k] & REDIR_OUTERR),
                        rhow[k]);
        if (f < 0) {
            e = -f;
            complain("can't redirect to", rname[k], e);
        } else {
            for (i = 0; i < STD_PATHS; i = i + 1) {
                if ((rmask[k] & (1 << i)) != 0 && saved[i] < 0) {
                    take_path(i, f, &saved[i]);
                }
            }
            q9_close(f);
        }
    }
    if (e != 0) {
        pid = -e;
    } else if (builtin(st, name, args) != 0) {
        pid = 0;
    } else {
        pid = start(st, name, args);
    }
    for (i = PATH_STDERR; i >= 0; i = i - 1) {
        restore(i, saved[i]);
    }
    restore(PATH_STDOUT, s1);
    restore(PATH_STDIN, s0);
    if (pid < 0 && e == 0) {
        complain("can't execute", name, -pid);
    }
    if (pid < 0) {
        st->status = -pid;
    }
    if (ex != 0) {
        if (pid > 0) {
            wait_for(st, &pid, 1);
        }
        q9_exit(st->status);
    }
    return pid;
}

//-------------------------------------------------------------------------------------------------
// Function:     pipeline
// Description:  Runs "a ! b ! c"; waits for the commands unless they run in the background.
// Parameter:    char *text                       pipeline (modified)
//               int background                   1: do not wait, print "+pid"
// Return:       -
//-------------------------------------------------------------------------------------------------
static void pipeline(Q9SH_State *st, char *text, int background)
{
    char *part[MAX_STAGES];
    long pids[MAX_STAGES];
    long n;
    long i;
    long in;
    long pp;
    char *p;
    char q;

    n = 0;
    part[n] = text;
    n = n + 1;
    q = 0;
    for (p = text; *p != 0; p = p + 1) {
        if (q != 0) {
            if (*p == q) {
                q = 0;
            }
        } else if (*p == '"' || *p == CHAR_QUOTE) {
            q = *p;
        } else if ((*p == '!' || *p == '|') && n < MAX_STAGES) {
            *p = 0;
            part[n] = p + 1;
            n = n + 1;
        }
    }
    in = -1;
    for (i = 0; i < n; i = i + 1) {
        pp = -1;
        if (i + 1 < n) {
            pp = q9_open("/pipe", Q9_UPDATE);
            if (pp < 0) {
                complain("can't open", "/pipe", -pp);
                st->status = -pp;
                break;
            }
        }
        pids[i] = stage(st, part[i], in, pp);
        if (in >= 0) {
            q9_close(in);
        }
        in = pp;
    }
    if (in >= 0) {
        q9_close(in);
    }
    n = i;
    for (i = 0; i < n; i = i + 1) {
        if (pids[i] > 0) {
            if (background != 0) {
                if (!st->tty) continue;
                put(PATH_STDERR, "+");
                put_num(PATH_STDERR, pids[i]);
                put_cr(PATH_STDERR);
            }
        }
    }
    if (background != 0) {
        st->status = 0;
    } else {
        wait_for(st, pids, n);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     run_line
// Description:  Splits a line at ';' and '&' (outside quotes) and runs each part.
// Parameter:    char *line                       command line (modified)
// Return:       -
//-------------------------------------------------------------------------------------------------
static void run_line(Q9SH_State *st, char *line)
{
    char *p;
    char *start_of;
    char c;
    char q;

    p = skip(line);
    if (*p == '*' || *p == 0) {
        return;
    }
    start_of = p;
    q = 0;
    for (;;) {
        c = *p;
        if (q != 0 && c != 0) {
            if (c == q) {
                q = 0;
            }
        } else if (c == '"' || c == CHAR_QUOTE) {
            q = c;
        } else if (c == ';' || c == '&' || c == 0) {
            *p = 0;
            pipeline(st, start_of, (c == '&') ? 1 : 0);
            if (c == 0 || st->quit != 0) {
                return;
            }
            start_of = p + 1;
        }
        p = p + 1;
    }
}

//=================================================================================================
// Prompt, history, Tab completion and interactive line editing
//=================================================================================================

static char lower_ch(char c)
{
    if (c >= 'A' && c <= 'Z') {
        return (char)(c + ('a' - 'A'));
    }
    return c;
}

static int prefix_ieq(char *text, char *prefix, long plen)
{
    long i;

    for (i = 0; i < plen; i = i + 1) {
        if (text[i] == 0 || lower_ch(text[i]) != lower_ch(prefix[i])) {
            return 0;
        }
    }
    return 1;
}

static int same_ieq(char *a, char *b)
{
    long i;

    for (i = 0; a[i] != 0 || b[i] != 0; i = i + 1) {
        if (lower_ch(a[i]) != lower_ch(b[i])) {
            return 0;
        }
    }
    return 1;
}

static void cwd_refresh(Q9SH_State *st)
{
#ifdef Q9SH_Q9_RUNTIME
    if (q9_getcwd(st->cwd, LINE_MAX) == 0 && st->cwd[0] != 0) {
        return;
    }
#endif
    if (st->cwd[0] == 0) {
        copy(st->cwd, "/dd", LINE_MAX);
    }
}

static void cwd_update(Q9SH_State *st, char *arg)
{
    char next[LINE_MAX];
    char *p;
    long n;
    long seg;

#ifdef Q9SH_Q9_RUNTIME
    if (q9_getcwd(st->cwd, LINE_MAX) == 0 && st->cwd[0] != 0) {
        return;
    }
#endif
    if (arg[0] == '/') {
        next[0] = '/';
        next[1] = 0;
        n = 1;
        p = arg + 1;
    } else {
        copy(next, st->cwd[0] != 0 ? st->cwd : "/dd", LINE_MAX);
        n = len(next);
        p = arg;
    }
    while (*p != 0) {
        while (*p == '/') {
            p = p + 1;
        }
        if (*p == 0) {
            break;
        }
        seg = 0;
        while (p[seg] != 0 && p[seg] != '/') {
            seg = seg + 1;
        }
        if (seg == 1 && p[0] == '.') {
            // stay in current directory
        } else if (seg == 2 && p[0] == '.' && p[1] == '.') {
            while (n > 1 && next[n - 1] != '/') {
                n = n - 1;
            }
            if (n > 1) {
                n = n - 1;
            }
            next[n] = 0;
        } else {
            if (n > 1 && n < LINE_MAX - 1) {
                next[n] = '/';
                n = n + 1;
            }
            while (seg > 0 && n < LINE_MAX - 1) {
                next[n] = *p;
                n = n + 1;
                p = p + 1;
                seg = seg - 1;
            }
            next[n] = 0;
        }
        p = p + seg;
    }
    if (n == 0) {
        next[0] = '/';
        next[1] = 0;
    }
    copy(st->cwd, next, LINE_MAX);
}

static char *host_name(Q9SH_State *st)
{
    char *h;

    h = env_get(st, "HOSTNAME");
    if (h != 0 && *h != 0) {
        return h;
    }
    h = env_get(st, "HOST");
    if (h != 0 && *h != 0) {
        return h;
    }
#ifdef Q9SH_PLATFORM_NAME
    return (char *)Q9SH_PLATFORM_NAME;
#else
    return (char *)"q9";
#endif
}

static void append_str(char *dst, long *pos, long max, char *src)
{
    long i;

    i = 0;
    while (src[i] != 0 && *pos < max - 1) {
        dst[*pos] = src[i];
        *pos = *pos + 1;
        i = i + 1;
    }
    dst[*pos] = 0;
}

static void format_prompt(Q9SH_State *st, char *out, long max)
{
    char *tpl;
    char *v;
    char vname[32];
    long o;
    long k;

    out[0] = 0;
    if (st->prompt[0] == 0) {
        return;
    }
    tpl = env_get(st, "PROMPT");
    if (!tpl && st->path_prompt) tpl = (char *)"%w$ ";
    if (tpl == 0 || *tpl == 0) {
        copy(out, st->prompt, max);
        return;
    }
    cwd_refresh(st);
    o = 0;
    while (*tpl != 0 && o < max - 1) {
        if ((*tpl == '\\' || *tpl == '%') && tpl[1] != 0) {
            char c = tpl[1];
            tpl = tpl + 2;
            if (c == 'w' || c == 'p') {
                append_str(out, &o, max, st->cwd);
            } else if (c == 'W') {
                v = base_name(st->cwd);
                append_str(out, &o, max, (*v != 0) ? v : st->cwd);
            } else if (c == 'h') {
                append_str(out, &o, max, host_name(st));
            } else if (c == 'u') {
                v = env_get(st, "USER");
                append_str(out, &o, max, (v != 0 && *v != 0) ? v : (char *)"q9");
            } else if (c == '$' || c == '\\' || c == '%') {
                out[o] = c;
                o = o + 1;
                out[o] = 0;
            } else {
                out[o] = c;
                o = o + 1;
                out[o] = 0;
            }
        } else if (*tpl == '$' && ((tpl[1] >= 'A' && tpl[1] <= 'Z') ||
                                   (tpl[1] >= 'a' && tpl[1] <= 'z') || tpl[1] == '_')) {
            tpl = tpl + 1;
            k = 0;
            while (((*tpl >= 'A' && *tpl <= 'Z') || (*tpl >= 'a' && *tpl <= 'z') ||
                    (*tpl >= '0' && *tpl <= '9') || *tpl == '_') && k < 31) {
                vname[k] = *tpl;
                k = k + 1;
                tpl = tpl + 1;
            }
            vname[k] = 0;
            if (same(vname, "PWD")) {
                append_str(out, &o, max, st->cwd);
            } else if (same(vname, "HOSTNAME") || same(vname, "HOST")) {
                append_str(out, &o, max, host_name(st));
            } else {
                v = env_get(st, vname);
                if (v != 0) {
                    append_str(out, &o, max, v);
                }
            }
        } else {
            out[o] = *tpl;
            o = o + 1;
            out[o] = 0;
            tpl = tpl + 1;
        }
    }
}

static char *hist_get(Q9SH_State *st, long index)
{
    long slot;

    if (index < 0 || index >= st->hist_count) {
        return (char *)"";
    }
    if (st->hist_count < HIST_MAX) {
        slot = index;
    } else {
        slot = (st->hist_head + index) % HIST_MAX;
    }
    return st->hist[slot];
}

static void hist_add(Q9SH_State *st, char *line)
{
    char *p;

    p = skip(line);
    if (*p == 0) {
        return;
    }
    if (st->hist_count > 0 && same(hist_get(st, st->hist_count - 1), line)) {
        return;
    }
    copy(st->hist[st->hist_head], line, LINE_MAX);
    st->hist_head = (st->hist_head + 1) % HIST_MAX;
    if (st->hist_count < HIST_MAX) {
        st->hist_count = st->hist_count + 1;
    }
}

// Screen columns of a text range. Native terminals show UTF-8, one column per character.
static long columns(char *text, long from, long to)
{
#ifdef Q9SH_Q9_RUNTIME
    return (long)q9_utf8_columns((const uint8_t *)text, (unsigned)from, (unsigned)to);
#else
    (void)text;
    return to - from;
#endif
}

// Keep the prompt and unchanged prefix in place. A CR can advance a
// record-oriented console, and WinMan handles BS across soft wraps.
static void edit_tail(char *line, long start, long length, long cursor, int erase)
{
    char output[2 * LINE_MAX + 2];
    long i, n = 0;
    for (i = start; i < length; ++i) output[n++] = line[i];
    for (i = 0; i < erase; ++i) output[n++] = ' ';
    for (i = columns(line, cursor, length) + erase; i > 0; --i) output[n++] = '\b';
    if (n) q9_write(PATH_STDOUT, output, n);
}

static void replace_input(char *line, long length, long cursor, long old_columns, long old_cursor)
{
    long now = columns(line, 0, length);
    // Rewind from the actual insertion point, including a partially edited draft.
    while (old_cursor > 0) {
        long count = old_cursor > 16 ? 16 : old_cursor;
        q9_write(PATH_STDOUT, "\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b", count);
        old_cursor -= count;
    }
    edit_tail(line, 0, length, cursor, old_columns > now ? old_columns - now : 0);
}

#ifndef Q9SH_Q9_RUNTIME
static void delete_at(char *line, long *length, long cursor)
{
    long i;
    for (i = cursor; i < *length; ++i) line[i] = line[i + 1];
    --*length;
    edit_tail(line, cursor, *length, cursor, 1);
}

static void redraw_line(char *prompt, char *buf, long length, long cursor)
{
    long i;

    put(PATH_STDOUT, "\r");
    put(PATH_STDOUT, prompt);
    if (length > 0) {
        q9_write(PATH_STDOUT, buf, length);
    }
    put(PATH_STDOUT, "\033[K");
    for (i = length; i > cursor; i = i - 1) {
        put(PATH_STDOUT, "\b");
    }
}

#endif

static int tab_add_match(char matches[TAB_MAX_MATCHES][TAB_NAME_MAX], long *nmatch, char *name)
{
    long i;

    for (i = 0; i < *nmatch; i = i + 1) {
        if (same_ieq(matches[i], name)) {
            return 0;
        }
    }
    if (*nmatch < TAB_MAX_MATCHES) {
        copy(matches[*nmatch], name, TAB_NAME_MAX);
        *nmatch = *nmatch + 1;
        return 1;
    }
    return 0;
}

static void tab_scan_dir(char *dir_path, char *prefix, long plen,
                         char matches[TAB_MAX_MATCHES][TAB_NAME_MAX], long *nmatch)
{
    long fd;
    long record = 0;
    char name[TAB_NAME_MAX];

    fd = q9_open(dir_path, Q9_DIR | Q9_READ);
    if (fd < 0) {
        return;
    }
    while (read_dir_name(fd, &record, name) != 0) {
        if (name[0] == '.' && plen == 0) {
            continue;
        }
        if (prefix_ieq(name, prefix, plen)) {
            tab_add_match(matches, nmatch, name);
        }
    }
    q9_close(fd);
}

static int is_dir_path(char *path)
{
    long fd;

    fd = q9_open(path, Q9_DIR | Q9_READ);
    if (fd >= 0) {
        q9_close(fd);
        return 1;
    }
    return 0;
}

static void complete_tab(Q9SH_State *st, char *prompt, char *buf, long *length, long *cursor)
{
    char matches[TAB_MAX_MATCHES][TAB_NAME_MAX];
    char dir_part[LINE_MAX];
    char open_dir[LINE_MAX];
    char full[LINE_MAX];
    char *prefix;
    long nmatch;
    long wstart;
    long slash;
    long plen;
    long i;
    long k;
    long common;
    long add;
    long is_cmd;

    long old_columns = columns(buf, 0, *length), old_cursor = columns(buf, 0, *cursor);
    wstart = *cursor;
    while (wstart > 0 && !is_space(buf[wstart - 1]) && buf[wstart - 1] != ';' &&
           buf[wstart - 1] != '|' && buf[wstart - 1] != '!' &&
           buf[wstart - 1] != '<' && buf[wstart - 1] != '>') {
        wstart = wstart - 1;
    }
    is_cmd = 1;
    for (i = 0; i < wstart; i = i + 1) {
        if (!is_space(buf[i])) {
            if (buf[i] == ';' || buf[i] == '|' || buf[i] == '!' || buf[i] == '&') {
                is_cmd = 1;
            } else {
                is_cmd = 0;
            }
        }
    }
    slash = -1;
    for (i = wstart; i < *cursor; i = i + 1) {
        if (buf[i] == '/') {
            slash = i;
        }
    }
    if (slash >= 0) {
        long dlen = slash - wstart + 1;
        for (i = 0; i < dlen && i < LINE_MAX - 1; i = i + 1) {
            dir_part[i] = buf[wstart + i];
        }
        dir_part[i] = 0;
        copy(open_dir, dir_part, LINE_MAX);
        if (len(open_dir) > 1 && open_dir[len(open_dir) - 1] == '/') {
            open_dir[len(open_dir) - 1] = 0;
        }
        prefix = buf + slash + 1;
        plen = *cursor - (slash + 1);
    } else {
        dir_part[0] = 0;
        copy(open_dir, ".", LINE_MAX);
        prefix = buf + wstart;
        plen = *cursor - wstart;
    }

    nmatch = 0;
    tab_scan_dir(open_dir, prefix, plen, matches, &nmatch);

    // If completing the first word without a slash, also scan PATH and built-ins
    if (is_cmd != 0 && slash < 0) {
        char *path = env_get(st, "PATH");
        char *builtins_list[21];
        long nb;
#ifdef Q9SH_Q9_RUNTIME
        if (!path) path = "/dd/CMDS:/dd/scripts";
#endif
        while (path != 0 && *path != 0) {
            while (*path == ':') path = path + 1;
            if (*path == 0) break;
            k = 0;
            while (*path != 0 && *path != ':' && k < LINE_MAX - 1) {
                open_dir[k] = *path;
                k = k + 1;
                path = path + 1;
            }
            open_dir[k] = 0;
            if (k > 0) {
                tab_scan_dir(open_dir, prefix, plen, matches, &nmatch);
            }
        }
        builtins_list[0] = (char *)"cd";
        builtins_list[1] = (char *)"chd";
        builtins_list[2] = (char *)"chx";
        builtins_list[3] = (char *)"echo";
        builtins_list[4] = (char *)"env";
        builtins_list[5] = (char *)"ex";
        builtins_list[6] = (char *)"exit";
        builtins_list[7] = (char *)"help";
        builtins_list[8] = (char *)"history";
        builtins_list[9] = (char *)"kill";
        builtins_list[10] = (char *)"logout";
        builtins_list[11] = (char *)"printenv";
        builtins_list[12] = (char *)"profile";
        builtins_list[13] = (char *)"resize";
        builtins_list[14] = (char *)"set";
        builtins_list[15] = (char *)"setenv";
        builtins_list[16] = (char *)"unset";
        builtins_list[17] = (char *)"unsetenv";
        builtins_list[18] = (char *)"ver";
        builtins_list[19] = (char *)"wait";
#ifdef Q9SH_Q9_RUNTIME
        builtins_list[20] = (char *)"setup";
#else
        builtins_list[20] = 0;
#endif
        for (nb = 0; nb < 21 && builtins_list[nb]; nb = nb + 1) {
            if (prefix_ieq(builtins_list[nb], prefix, plen)) {
                tab_add_match(matches, &nmatch, builtins_list[nb]);
            }
        }
    }

    if (nmatch == 0) {
        return;
    }
    if (nmatch == 1) {
        char *m = matches[0];
        long mlen = len(m);
        long pstart = (slash >= 0) ? (slash + 1) : wstart;
        char extra = 0;
        long dlen;

        // Check if this match is a directory
        copy(full, dir_part, LINE_MAX);
        dlen = len(full);
        copy(full + dlen, m, LINE_MAX - dlen);
        if (is_dir_path(full)) {
            extra = '/';
        } else if (*cursor == *length) {
            extra = ' ';
        }
        add = (mlen - plen) + (extra != 0 ? 1 : 0);
        if (*length + add >= LINE_MAX - 1) {
            return;
        }
        for (i = *length; i >= *cursor; i = i - 1) {
            buf[i + add] = buf[i];
        }
        for (i = 0; i < mlen; i = i + 1) {
            buf[pstart + i] = m[i];
        }
        if (extra != 0) {
            buf[pstart + mlen] = extra;
        }
        *length = *length + add;
        *cursor = pstart + mlen + (extra != 0 ? 1 : 0);
        replace_input(buf, *length, *cursor, old_columns, old_cursor);
        return;
    }

    // Multiple matches: compute longest common prefix
    common = len(matches[0]);
    for (i = 1; i < nmatch; i = i + 1) {
        k = 0;
        while (k < common && matches[i][k] != 0 &&
               lower_ch(matches[0][k]) == lower_ch(matches[i][k])) {
            k = k + 1;
        }
        common = k;
    }
#ifdef Q9SH_Q9_RUNTIME
    // Names may differ inside a character. Complete whole characters only.
    while (common > 0 && ((unsigned char)matches[0][common] & 0xC0U) == 0x80U) {
        common = common - 1;
    }
#endif
    if (common > plen) {
        long pstart = (slash >= 0) ? (slash + 1) : wstart;
        add = common - plen;
        if (*length + add < LINE_MAX - 1) {
            for (i = *length; i >= *cursor; i = i - 1) {
                buf[i + add] = buf[i];
            }
            for (i = 0; i < common; i = i + 1) {
                buf[pstart + i] = matches[0][i];
            }
            *length = *length + add;
            *cursor = pstart + common;
            replace_input(buf, *length, *cursor, old_columns, old_cursor);
            return;
        }
    }

    // List all candidates and redraw prompt + line
    put_cr(PATH_STDOUT);
    for (i = 0; i < nmatch; i = i + 1) {
        if (i > 0) {
            put(PATH_STDOUT, "  ");
        }
        put(PATH_STDOUT, matches[i]);
    }
    put_cr(PATH_STDOUT);
    put(PATH_STDOUT, prompt);
    edit_tail(buf, 0, *length, *cursor, 0);
}

#ifndef Q9SH_Q9_RUNTIME
static long read_key_byte(long path, unsigned char *ch)
{
#ifdef Q9SH_Q9_RUNTIME
    return q9_readkey(path, ch, 1);
#else
    return q9_read(path, (char *)ch, 1);
#endif
}

#endif
static void fmt_uint(char *buf, long v)
{
    char tmp[NUM_BUF];
    long i = 0;
    long k = 0;

    if (v <= 0) {
        buf[0] = '0';
        buf[1] = 0;
        return;
    }
    while (v > 0 && i < NUM_BUF - 1) {
        tmp[i] = (char)('0' + (v % 10));
        v = v / 10;
        i = i + 1;
    }
    while (i > 0) {
        i = i - 1;
        buf[k] = tmp[i];
        k = k + 1;
    }
    buf[k] = 0;
}

#ifdef Q9SH_Q9_RUNTIME
static int read_key_timeout(long path, unsigned char *ch, long max_ticks)
{
    long t;

    for (t = 0; t < max_ticks; t = t + 1) {
        if (q9_ready((uint32_t)path) > 0) {
            return (q9_read((uint32_t)path, ch, 1) == 1) ? 1 : 0;
        }
        q9_sleep(1);
    }
    return 0;
}
#endif

static void term_resize(Q9SH_State *st, int verbose)
{
    long rows = 0;
    long cols = 0;
    char rbuf[NUM_BUF];
    char cbuf[NUM_BUF];

#ifdef Q9SH_Q9_RUNTIME
    uint32_t grid = 0;
    if (st->tty && !q9_getstat(PATH_STDIN, Q9A_SS_WSIZE, &grid) && grid) {
        cols = grid & 65535;
        rows = grid >> 16;
    } else if (st->tty && (verbose || st->term_dsr_ok)) {
        unsigned char ch = 0;
        put(PATH_STDOUT, "\0337\033[999;999H\033[6n\0338");
        if (read_key_timeout(PATH_STDIN, &ch, 20) && ch == 27U &&
            read_key_timeout(PATH_STDIN, &ch, 8) && ch == '[') {
            while (read_key_timeout(PATH_STDIN, &ch, 8) && ch >= '0' && ch <= '9') {
                rows = rows * 10 + (long)(ch - '0');
            }
            if (ch == ';') {
                while (read_key_timeout(PATH_STDIN, &ch, 8) && ch >= '0' && ch <= '9') {
                    cols = cols * 10 + (long)(ch - '0');
                }
            }
            if (ch != 'R' || rows < 4 || rows > 300 || cols < 20 || cols > 400) {
                rows = 0;
                cols = 0;
            } else {
                st->term_dsr_ok = 1;
            }
        }
    }
#endif
    if (rows == 0 || cols == 0) {
        if (verbose == 0 && st->term_dsr_ok != 0) {
            return;
        }
        rows = 24;
        cols = 80;
    }
    fmt_uint(rbuf, rows);
    fmt_uint(cbuf, cols);
    env_set(st, "TERMROWS", rbuf);
    env_set(st, "TERMCOLS", cbuf);
    if (verbose != 0) {
        put(PATH_STDOUT, "TERMROWS=");
        put(PATH_STDOUT, rbuf);
        put(PATH_STDOUT, " TERMCOLS=");
        put(PATH_STDOUT, cbuf);
        put_cr(PATH_STDOUT);
    }
}

#ifdef Q9SH_Q9_RUNTIME
/* Only the shell knows the history ring and command search path. */
static long read_tty_line(Q9SH_State *st, long path, char *line, long max)
{
    struct q9_scf_preset *edit = &st->edit;
    char prompt[PROMPT_OUT_MAX], draft[LINE_MAX];
    if (st->term_dsr_ok && !q9_ready(path)) term_resize(st,0);
    format_prompt(st,prompt,PROMPT_OUT_MAX);
    for (;;) {
        long pos = st->hist_count;
        edit->length = edit->cursor = 0;
        edit->breaks = (1U<<9)|(1U<<14)|(1U<<16);
        put(PATH_STDOUT,prompt);
        for (;;) {
            long status = q9_setstat(path,Q9A_SS_PRELOAD,edit);
            if (status == -Q9_ERR_DEVBSY) { q9_sleep(1); continue; }
            if (status && status != -Q9_ERR_UNKSVC) return status;
            long n = q9_readprompt(path,line,max);
            if (n == -Q9_ERR_USIGP) {
                put(PATH_STDOUT,"^C");
                put_cr(PATH_STDOUT);
                break;
            }
            if (status || n <= 0 || line[n-1] == 13) return n;
            long cursor = 0, length = n-1;
            while (cursor < n && line[cursor]!=9 && line[cursor]!=14 && line[cursor]!=16) ++cursor;
            if (cursor == n) return n;
            int key = line[cursor];
            for (long i=0; i<length; ++i) edit->text[i]=line[i+(i>=cursor)];
            edit->text[length]=0;
            if (key == 9) complete_tab(st,prompt,edit->text,&length,&cursor);
            else if ((key == 16 && pos > 0) || (key == 14 && pos < st->hist_count)) {
                if (pos == st->hist_count) copy(draft,edit->text,LINE_MAX);
                long old_columns = columns(edit->text,0,length), old_cursor = columns(edit->text,0,cursor);
                pos += key == 16 ? -1 : 1;
                copy(edit->text,pos == st->hist_count ? draft : hist_get(st,pos),LINE_MAX-1);
                long recalled = len(edit->text);
                replace_input(edit->text,recalled,recalled,old_columns,old_cursor);
                cursor = length = recalled;
            }
            edit->length = length;
            edit->cursor = cursor;
        }
    }
}
#else
static long read_tty_line(Q9SH_State *st, long path, char *line, long max)
{
    char prompt[PROMPT_OUT_MAX];
    char draft[LINE_MAX];
    long length;
    long cursor;
    long hist_pos;
    long n;
    long i;
    unsigned char ch;
    char saved_opt[OPT_BUF];
    char raw_opt[OPT_BUF];
    int has_opt = 0;

    format_prompt(st, prompt, PROMPT_OUT_MAX);
    if (prompt[0] != 0) {
        put(PATH_STDOUT, prompt);
    }

    if (q9_getopt(path, saved_opt) == 0) {
        for (i = 0; i < OPT_BUF; i = i + 1) {
            raw_opt[i] = saved_opt[i];
        }
        raw_opt[4] = 0;                 // PD_EKO = 0 for raw editing on 68k SCF
        raw_opt[12] = 0;                // PD_EOF = 0 so ESC (arrow keys) does not trigger EOF
        if (q9_setopt(path, raw_opt) == 0) {
            has_opt = 1;
        }
    }
    if (!has_opt) {
        return q9_readln(path, line, max);
    }

    length = 0;
    cursor = 0;
    line[0] = 0;
    draft[0] = 0;
    hist_pos = st->hist_count;

    for (;;) {
        n = read_key_byte(path, &ch);
        if (n == -(long)Q9_ERR_USIGP) {
            put(PATH_STDOUT, "^C");
            put_cr(PATH_STDOUT);
            length = 0;
            cursor = 0;
            line[0] = 0;
            hist_pos = st->hist_count;
            format_prompt(st, prompt, PROMPT_OUT_MAX);
            if (prompt[0] != 0) {
                put(PATH_STDOUT, prompt);
            }
            continue;
        }
        if (n <= 0) {
            line[length] = 0;
            q9_setopt(path, saved_opt);
            return (length > 0) ? length : n;
        }
        if (st->skip_lf != 0) {
            st->skip_lf = 0;
            if (ch == '\n') {
                continue;
            }
        }
        if (ch == '\r' || ch == '\n') {
            if (ch == '\r') {
                st->skip_lf = 1;
            }
            put_cr(PATH_STDOUT);
            line[length] = CHAR_CR;
            q9_setopt(path, saved_opt);
            return length + 1;
        }
        if (ch == 3U) {                 // Ctrl-C
            put(PATH_STDOUT, "^C");
            put_cr(PATH_STDOUT);
            length = 0;
            cursor = 0;
            line[0] = 0;
            hist_pos = st->hist_count;
            format_prompt(st, prompt, PROMPT_OUT_MAX);
            if (prompt[0] != 0) {
                put(PATH_STDOUT, prompt);
            }
            continue;
        }
        if (ch == 4U) {                 // Ctrl-D
            if (length == 0) {
                put_cr(PATH_STDOUT);
                q9_setopt(path, saved_opt);
                return 0;
            }
            if (cursor < length) {
                delete_at(line, &length, cursor);
            }
            continue;
        }
        if (ch == '\t') {               // Tab completion
            complete_tab(st, prompt, line, &length, &cursor);
            continue;
        }
        if (ch == 127U && st->del_forward) {
            if (cursor < length) delete_at(line, &length, cursor);
            continue;
        }
        if (ch == 8U || ch == 127U) {   // Backspace / DEL
            if (cursor > 0) {
                --cursor;
                put(PATH_STDOUT, "\b");
                delete_at(line, &length, cursor);
            }
            continue;
        }
        if (ch == 1U) {                 // Ctrl-A (Home)
            if (cursor > 0) {
                cursor = 0;
                redraw_line(prompt, line, length, cursor);
            }
            continue;
        }
        if (ch == 5U) {                 // Ctrl-E (End)
            if (cursor < length) {
                cursor = length;
                redraw_line(prompt, line, length, cursor);
            }
            continue;
        }
        if (ch == 2U) {                 // Ctrl-B (Left)
            if (cursor > 0) {
                cursor = cursor - 1;
                put(PATH_STDOUT, "\b");
            }
            continue;
        }
        if (ch == 6U) {                 // Ctrl-F (Right)
            if (cursor < length) {
                q9_write(PATH_STDOUT, line + cursor, 1);
                cursor = cursor + 1;
            }
            continue;
        }
        if (ch == 21U) {                // Ctrl-U (clear line)
            length = 0;
            cursor = 0;
            line[0] = 0;
            redraw_line(prompt, line, length, cursor);
            continue;
        }
        if (ch == 11U) {                // Ctrl-K (kill to end)
            if (cursor < length) {
                length = cursor;
                line[length] = 0;
                redraw_line(prompt, line, length, cursor);
            }
            continue;
        }
        if (ch == 16U || ch == 14U) {   // Ctrl-P (Up) / Ctrl-N (Down)
            if (ch == 16U && hist_pos > 0) {
                if (hist_pos == st->hist_count) {
                    copy(draft, line, LINE_MAX);
                }
                hist_pos = hist_pos - 1;
                copy(line, hist_get(st, hist_pos), max);
                length = len(line);
                cursor = length;
                redraw_line(prompt, line, length, cursor);
            } else if (ch == 14U && hist_pos < st->hist_count) {
                hist_pos = hist_pos + 1;
                if (hist_pos == st->hist_count) {
                    copy(line, draft, max);
                } else {
                    copy(line, hist_get(st, hist_pos), max);
                }
                length = len(line);
                cursor = length;
                redraw_line(prompt, line, length, cursor);
            }
            continue;
        }
        if (ch == 27U) {                // ESC sequence (ANSI arrows, Home, End, Delete)
            unsigned char s1 = 0;
            unsigned char s2 = 0;
            if (read_key_byte(path, &s1) <= 0) {
                continue;
            }
            if (s1 == '[' || s1 == 'O') {
                if (read_key_byte(path, &s2) <= 0) {
                    continue;
                }
                if (s2 == 'A') {        // Up arrow
                    if (hist_pos > 0) {
                        if (hist_pos == st->hist_count) {
                            copy(draft, line, LINE_MAX);
                        }
                        hist_pos = hist_pos - 1;
                        copy(line, hist_get(st, hist_pos), max);
                        length = len(line);
                        cursor = length;
                        redraw_line(prompt, line, length, cursor);
                    }
                } else if (s2 == 'B') { // Down arrow
                    if (hist_pos < st->hist_count) {
                        hist_pos = hist_pos + 1;
                        if (hist_pos == st->hist_count) {
                            copy(line, draft, max);
                        } else {
                            copy(line, hist_get(st, hist_pos), max);
                        }
                        length = len(line);
                        cursor = length;
                        redraw_line(prompt, line, length, cursor);
                    }
                } else if (s2 == 'C') { // Right arrow
                    if (cursor < length) {
                        q9_write(PATH_STDOUT, line + cursor, 1);
                        cursor = cursor + 1;
                    }
                } else if (s2 == 'D') { // Left arrow
                    if (cursor > 0) {
                        cursor = cursor - 1;
                        put(PATH_STDOUT, "\b");
                    }
                } else if (s2 == 'H') { // Home
                    cursor = 0;
                    redraw_line(prompt, line, length, cursor);
                } else if (s2 == 'F') { // End
                    cursor = length;
                    redraw_line(prompt, line, length, cursor);
                } else if (s2 >= '1' && s2 <= '6') {
                    unsigned char s3 = 0;
                    if (read_key_byte(path, &s3) > 0 && s3 == '~') {
                        if (s2 == '1') {
                            cursor = 0;
                            redraw_line(prompt, line, length, cursor);
                        } else if (s2 == '4') {
                            cursor = length;
                            redraw_line(prompt, line, length, cursor);
                        } else if (s2 == '3' && cursor < length) {
                            delete_at(line, &length, cursor);
                        }
                    }
                }
            }
            continue;
        }
        if (ch >= 32U && ch < 127U && length < max - 1) {
            if (cursor == length) {
                line[length] = (char)ch;
                length = length + 1;
                cursor = cursor + 1;
                line[length] = 0;
                q9_write(PATH_STDOUT, (char *)&ch, 1);
            } else {
                for (i = length; i >= cursor; i = i - 1) {
                    line[i + 1] = line[i];
                }
                line[cursor] = (char)ch;
                length = length + 1;
                cursor = cursor + 1;
                edit_tail(line, cursor - 1, length, cursor, 0);
            }
        }
    }
}

#endif

//-------------------------------------------------------------------------------------------------
// Function:     run_input
// Description:  Reads and runs lines from a path until its end, or until an error with -x when
//               the input is no terminal.
// Parameter:    long path                        input path
// Return:       -
//-------------------------------------------------------------------------------------------------
static void run_input(Q9SH_State *st, long path)
{
    char line[LINE_MAX];
    long n;
    long i;

    for (;;) {
        if (st->tty != 0 && path == PATH_STDIN) {
            n = read_tty_line(st, path, line, LINE_MAX - 1);
        } else {
            n = q9_readln(path, line, LINE_MAX - 1);
        }
        if (n <= 0) {
            break;
        }
        for (i = 0; i < n; i = i + 1) {
            if (line[i] == CHAR_CR) {
                break;
            }
        }
        line[i] = CHAR_CR;
        if (st->echo != 0 && i > 0) {
            q9_writln(PATH_STDERR, line, i + 1);
        }
        line[i] = 0;
        if (st->tty != 0 && path == PATH_STDIN) {
            hist_add(st, line);
        }
        st->status = 0;
        run_line(st, line);
        if (st->status != 0 && st->abort != 0 && (st->tty == 0 || path != PATH_STDIN)) {
            st->quit = 1;
        }
        if (st->quit != 0) {
            break;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Takes options and a command line from the parameters; without a command line
//               reads lines from standard input until its end.
// Parameter:    int argc                         number of arguments
//               char **argv                      arguments
// Return:       int                              status of the last command
//-------------------------------------------------------------------------------------------------
int q9sh_run(void *state, int argc, char **argv, char **inherited, long inherited_count)
{
    Q9SH_State *st = (Q9SH_State *)state;
    char *bytes = (char *)st;
#ifdef Q9SH_Q9_RUNTIME
    struct q9a_scf_path_options opt;
#else
    char opt[OPT_BUF];
#endif
    long i;
    long n;

    if (argc == 2 && same_ieq(argv[1], "-?")) {
        put(PATH_STDOUT, "Usage: q9sh [options] [command [arguments ...]]");
        put_cr(PATH_STDOUT);
        return 0;
    }
    for (i = 0; i < (long)sizeof(*st); i = i + 1) bytes[i] = 0;
    st->nenv = 0;
    st->echo = 0;
    st->abort = 1;
    st->quit = 0;
    st->status = 0;
#ifdef Q9SH_Q9_RUNTIME
    copy(st->prompt, "q9$ ", PROMPT_MAX);
#else
    copy(st->prompt, "$ ", PROMPT_MAX);
#endif
    if (inherited != 0) {
        for (i = 0; i < inherited_count && i < MAX_ENV; i = i + 1) {
            env_add(st, inherited[i], len(inherited[i]));
        }
    } else if (argc > 0) {
        env_inherit(st, argv[0]);
    }
    if (env_find(st, "SHELL") < 0) env_set(st, "SHELL", "q9sh");
    if (env_find(st, "TERM") < 0) env_set(st, "TERM", "/term");
    if (env_find(st, "LANGDEFAULT") < 0) env_set(st, "LANGDEFAULT", "EN");
    cwd_refresh(st);
#if defined(Q9SH_Q9_RUNTIME) && !defined(__LP64__)
    // On the parameter-block ABI, SS.Opt also succeeds on disk files.
    // Request the SCF-specific record to distinguish terminal input.
    st->tty = q9_getstat(PATH_STDIN, Q9A_SS_SCFOPT, &opt) == 0;
#elif defined(Q9SH_Q9_RUNTIME)
    st->tty = q9_getopt(PATH_STDIN, (char *)&opt) == 0;
#else
    // OS-9 path options: the first byte is the device type, 0 for SCF.
    st->tty = (q9_getopt(PATH_STDIN, opt) == 0 && opt[0] == 0) ? 1 : 0;
#endif

    // parameters: options, then a command line to run
    i = 1;
    while (i < argc && argv[i][0] == '-') {
        set_opts(st, argv[i]);
        i = i + 1;
    }
    if (i < argc) {
        n = 0;
        while (i < argc) {
            if (n > 0 && n < LINE_MAX - 1) {
                st->line[n] = ' ';
                n = n + 1;
            }
            copy(st->line + n, argv[i], LINE_MAX - n);
            n = len(st->line);
            i = i + 1;
        }
        run_line(st, st->line);
        return (int)st->status;
    }
#ifdef Q9SH_Q9_RUNTIME
    if (st->tty) {
        char preferences[SETUP_SIZE+1];
        if (setup_read(preferences)) setup_apply(st,preferences,0);
        term_resize(st, 0);
    }
#endif
    run_input(st, PATH_STDIN);
    return (int)((st->quit != 0) ? st->status : 0);
}

#ifdef Q9SH_Q9_RUNTIME
#define Q9SH_ARG_MAX 32U
#define Q9SH_ENV_MAX 24U
#define Q9SH_ENV_LEN 96U
#define Q9SH_MARK 0xFCU
static uint32_t q9sh_read_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static int32_t q9sh_start(void *state, const uint8_t *params, uint32_t size)
{
    char argbuf[LINE_MAX];
    char envbuf[Q9SH_ENV_MAX][Q9SH_ENV_LEN];
    char *argv[Q9SH_ARG_MAX];
    char *envp[Q9SH_ENV_MAX];
    uint32_t arglen = 0U, marker = size, envstart, i, argc = 1U, envc = 0U;
    argv[0] = (char *)"q9sh";
    for (i = 0U; i < size; ++i) {
        if (params[i] == Q9SH_MARK && i + 6U <= size && params[i + 1U] == 0U &&
            q9sh_read_be32(params + i + 2U) == i + 6U &&
            q9sh_read_be32(params + i + 2U) < size) {
            marker = i;
            break;
        }
    }
    while (arglen < size && params[arglen] != 0U && params[arglen] != '\r')
        ++arglen;
    if (marker != size) {
        envstart = arglen;
        if (envstart < size && params[envstart] == 0U) ++envstart;
        if (envstart < size && params[envstart] == '\r') ++envstart;
        while (envstart < marker && params[envstart] == 0U) ++envstart;
        i = envstart;
        while (i < marker && envc < Q9SH_ENV_MAX) {
            uint32_t start, n;
            while (i < marker && (params[i] == ' ' || params[i] == 0U || params[i] == '\r')) ++i;
            if (i >= marker) break;
            start = i;
            while (i < marker && params[i] != ' ' && params[i] != 0U && params[i] != '\r') ++i;
            n = i - start;
            if (n > 0U && n < Q9SH_ENV_LEN) {
                uint32_t j;
                for (j = 0U; j < n; ++j) envbuf[envc][j] = (char)params[start + j];
                envbuf[envc][n] = '\0';
                envp[envc] = envbuf[envc];
                ++envc;
            }
        }
    }
    if (arglen >= LINE_MAX) arglen = LINE_MAX - 1U;
    for (i = 0U; i < arglen; ++i) argbuf[i] = (char)params[i];
    argbuf[arglen] = '\0';
    i = 0U;
    while (i < arglen && argc < Q9SH_ARG_MAX) {
        uint32_t start;
        while (i < arglen && (argbuf[i] == ' ' || argbuf[i] == '\t')) ++i;
        if (i >= arglen) break;
        start = i;
        while (i < arglen && argbuf[i] != ' ' && argbuf[i] != '\t') ++i;
        if (i < arglen) argbuf[i++] = '\0';
        argv[argc++] = &argbuf[start];
    }
    return q9sh_run(state, (int)argc, argv, envp, (long)envc);
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    return q9sh_start(state, fp ? (const uint8_t *)fp->params : 0,
                      fp ? fp->param_size : 0U);
}

/* Native 64-bit ports pass a pointer-width process record, so expose the
   shared parameter parser without pretending it has the 32-bit layout. Only
   there: its static state would put mutable data into the module, which the
   32-bit program format (x86, ESP32) does not allow. */
#if UINTPTR_MAX > 0xFFFFFFFFu
int32_t q9_main_native(const char *params, uint32_t size)
{
#ifdef Q9SH_STACK_STATE
    Q9SH_State state = {0};
#else
    static Q9SH_State state;
#endif
    return q9sh_start(&state, (const uint8_t *)params, size);
}
#endif
#endif

#ifndef Q9SH_NO_NATIVE_MAIN
/* At file scope: QCC does not support static structures inside a function. */
static Q9SH_State q9sh_main_state;

int main(int argc, char **argv)
{
    return q9sh_run(&q9sh_main_state, argc, argv, 0, 0);
}
#endif
