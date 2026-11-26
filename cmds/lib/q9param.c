//-------------------------------------------------------------------------------------------------
// File:         q9param.c
//
// Description:  Builds a Q$Fork parameter block that carries an argument list and an
//               environment (the form bash reads and passes on), with the plain command line
//               in front so that ordinary programs still see their arguments.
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
// Layout (offsets relative to the block start):
//   args\0\r          words joined by one blank; no arguments: only \r
//   env1 env2 ...\0   environment strings, blank separated
//   [pad] $FC $00 L   L = offset of the program name (argv[0])
//   name\0 [pad] \r   pad so that the tables start on a long boundary
//   0                 argv[0] slot (filled in by the reader)
//   0                 slot for the first argument (only if there is one)
//   L ...             offsets of arguments 2..n
//   0                 end of the argument list
//   L ...             offsets of the environment strings
//   0                 end of the block
// The reader recognises the form by an even size and a zero last long; it walks the tables
// backwards from the end and writes a NUL in front of every string. Without arguments the long
// in front of the argv[0] slot must not be zero; the \r there makes sure of that. The block
// start is even: Q$Fork puts it at the top of the data area minus an even size.

#include "q9os.h"

#define MAXWORDS        32          // most words and environment strings
#define FIXED_BYTES     24          // marker, name offset, line ends and padding
#define TABLE_SLOTS     4           // fixed slots of the tables (argv[0], first argument, ends)
#define CHAR_CR         13          // line end
#define NAME_MARK       0xFC        // marker in front of the program name offset
#define NAME_SKIP       6           // marker, zero byte and offset long before the name
#define LONG_PAD        3           // low bits that end a long boundary after the \r

//-------------------------------------------------------------------------------------------------
// Function:     slen
// Description:  Length of a zero-terminated string.
// Parameter:    char *s                          string
// Return:       long                             length
//-------------------------------------------------------------------------------------------------
static long slen(char *s)
{
    long n;

    n = 0;
    while (s[n] != 0) {
        n = n + 1;
    }
    return n;
}

//-------------------------------------------------------------------------------------------------
// Function:     put_s
// Description:  Appends a string (without its NUL) at position n.
// Parameter:    char *b                          buffer
//               long n                           position
//               char *s                          string
// Return:       long                             new position
//-------------------------------------------------------------------------------------------------
static long put_s(char *b, long n, char *s)
{
    while (*s != 0) {
        b[n] = *s;
        n = n + 1;
        s = s + 1;
    }
    return n;
}

//-------------------------------------------------------------------------------------------------
// Function:     put_b
// Description:  Appends one byte at position n.
// Parameter:    char *b                          buffer
//               long n                           position
//               long v                           byte value
// Return:       long                             new position
//-------------------------------------------------------------------------------------------------
static long put_b(char *b, long n, long v)
{
    b[n] = (char)v;
    return n + 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     put_l
// Description:  Appends a long (big-endian) at position n.
// Parameter:    char *b                          buffer
//               long n                           position
//               long v                           value
// Return:       long                             new position
//-------------------------------------------------------------------------------------------------
static long put_l(char *b, long n, long v)
{
    b[n] = (char)(v >> 24);
    b[n + 1] = (char)(v >> 16);
    b[n + 2] = (char)(v >> 8);
    b[n + 3] = (char)v;
    return n + 4;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9_mkparam
// Description:  Builds the parameter block.
// Parameter:    char *buf                        output buffer
//               long size                        size of the buffer
//               char *prog                       program name (argv[0])
//               char *args                       arguments as one line, blank separated (may be 0)
//               char **env                       environment strings "NAME=value"
//               long envc                        number of environment strings
// Return:       long                             length of the block, or -1 if it does not fit
//                                                (or there are too many words)
//-------------------------------------------------------------------------------------------------
long q9_mkparam(char *buf, long size, char *prog, char *args, char **env, long envc)
{
    long woff[MAXWORDS];
    long eoff[MAXWORDS];
    long nw;
    long need;
    long n;
    long i;
    long a0;
    char *p;

    if (args == 0) {
        args = "";
    }
    if (envc > MAXWORDS) {
        return -1;
    }
    need = slen(args) + slen(prog) + FIXED_BYTES + 4 * (envc + MAXWORDS + TABLE_SLOTS);
    for (i = 0; i < envc; i = i + 1) {
        need = need + slen(env[i]) + 1;
    }
    if (need > size) {
        return -1;
    }

    // command line: words joined by one blank
    n = 0;
    nw = 0;
    p = args;
    for (;;) {
        while (*p == ' ') {
            p = p + 1;
        }
        if (*p == 0 || *p == CHAR_CR) {
            break;
        }
        if (nw == MAXWORDS) {
            return -1;
        }
        if (nw > 0) {
            n = put_b(buf, n, ' ');
        }
        woff[nw] = n;
        nw = nw + 1;
        while (*p != 0 && *p != ' ' && *p != CHAR_CR) {
            n = put_b(buf, n, *p);
            p = p + 1;
        }
    }
    if (nw > 0) {
        n = put_b(buf, n, 0);
    }
    n = put_b(buf, n, CHAR_CR);

    // environment strings
    for (i = 0; i < envc; i = i + 1) {
        if (i > 0) {
            n = put_b(buf, n, ' ');
        }
        eoff[i] = n;
        n = put_s(buf, n, env[i]);
    }
    n = put_b(buf, n, 0);
    if ((n & 1) != 0) {
        n = put_b(buf, n, 0);
    }

    // program name with its marker
    a0 = n + NAME_SKIP;
    n = put_b(buf, n, NAME_MARK);
    n = put_b(buf, n, 0);
    n = put_l(buf, n, a0);
    n = put_s(buf, n, prog);
    n = put_b(buf, n, 0);
    while ((n & LONG_PAD) != LONG_PAD) {
        n = put_b(buf, n, 0);
    }
    n = put_b(buf, n, CHAR_CR);

    // tables
    n = put_l(buf, n, 0);
    if (nw > 0) {
        n = put_l(buf, n, 0);
    }
    for (i = 1; i < nw; i = i + 1) {
        n = put_l(buf, n, woff[i]);
    }
    n = put_l(buf, n, 0);
    for (i = 0; i < envc; i = i + 1) {
        n = put_l(buf, n, eoff[i]);
    }
    n = put_l(buf, n, 0);
    return n;
}
