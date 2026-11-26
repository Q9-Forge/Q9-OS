//-------------------------------------------------------------------------------------------------
// File:         tmode.c
//
// Description:  tmode shows or changes the SCF options of an open path (Q$GetStt/Q$SetStt
//               SS_OPT). Built with -DQ9_XMODE it is xmode: the same options in the device
//               descriptor (defaults for paths opened later).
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
// Usage:   tmode [-w=<path>] [<param> ...]
//   no parameter      show all options of the path (default path 0)
//   name              switch a flag on (upc bsb bsl echo lf pause), or set a value option back
//                     to its default
//   noname            switch a flag off
//   name=hh           set a value option (hexadecimal)
//   normal            all options to their defaults
// xmode:   xmode <device> [<param> ...]   e.g. xmode /term pag=30
//   The option table of the descriptor is changed in memory; open paths keep their options.
// The change of tmode lasts as long as the path. Defaults are those of the Q9 term descriptor.
// Names and -w are accepted in any case: paths 0-2 share one path descriptor, so
// "tmode -w=1 upc" turns the input to capitals too.

#include "../lib/q9os.h"

#define NOPT            25          // number of options in the table
#define OPT_BUF         128         // size of the option section of a path
#define OPT_CLASS       0           // option section: device class
#define CLASS_SCF       0           // device class of SCF devices
#define CHAR_CR         13          // line end
#define CASE_DIFF       32          // distance of lower case from upper case letters
#define PATH_OUT        1           // standard output
#define PATH_ERR        2           // error path
#define MOD_ANY         0           // Q$Link: any module type

// name, offset in the option section, 1 = flag, default
static char *g_name[NOPT];
static long g_off[NOPT];
static long g_flag[NOPT];
static long g_def[NOPT];
static long g_n;
static char g_opt[OPT_BUF];

//-------------------------------------------------------------------------------------------------
// Function:     len
// Description:  Length of a zero-terminated string.
// Parameter:    char *s                          string
// Return:       long                             length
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
// Function:     put
// Description:  Writes a text (without line end) to the standard output.
// Parameter:    char *s                          text
// Return:       -
//-------------------------------------------------------------------------------------------------
static void put(char *s)
{
    q9_write(PATH_OUT, s, len(s));
}

//-------------------------------------------------------------------------------------------------
// Function:     put_cr
// Description:  Writes a line end to a path.
// Parameter:    long path                        path
// Return:       -
//-------------------------------------------------------------------------------------------------
static void put_cr(long path)
{
    char cr[1];

    cr[0] = CHAR_CR;
    q9_writln(path, cr, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     err
// Description:  Writes a message and a detail to the error path.
// Parameter:    char *s                          message
//               char *what                       detail
// Return:       -
//-------------------------------------------------------------------------------------------------
static void err(char *s, char *what)
{
    q9_write(PATH_ERR, s, len(s));
    q9_write(PATH_ERR, what, len(what));
    put_cr(PATH_ERR);
}

//-------------------------------------------------------------------------------------------------
// Function:     def
// Description:  Adds one option to the table.
// Parameter:    char *name                       option name
//               long off                         offset in the option section
//               long flag                        1 = flag, 0 = value
//               long dflt                        default value
// Return:       -
//-------------------------------------------------------------------------------------------------
static void def(char *name, long off, long flag, long dflt)
{
    g_name[g_n] = name;
    g_off[g_n] = off;
    g_flag[g_n] = flag;
    g_def[g_n] = dflt;
    g_n = g_n + 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     table
// Description:  Fills the table: option names with their offsets in the SCF option section,
//               kind and default.
// Parameter:    -
// Return:       -
//-------------------------------------------------------------------------------------------------
static void table(void)
{
    g_n = 0;
    def("upc", 1, 1, 0);                // upper case only
    def("bsb", 2, 1, 1);                // backspace erases
    def("bsl", 3, 1, 0);                // backspace over the line
    def("echo", 4, 1, 1);               // echo input
    def("lf", 5, 1, 1);                 // line feed after carriage return
    def("null", 6, 0, 0);               // null characters after a line end
    def("pause", 7, 1, 0);              // pause at the end of a page
    def("pag", 8, 0, 24);               // lines per page
    def("bsp", 9, 0, 0x08);             // backspace input character
    def("del", 10, 0, 0x18);            // delete line character
    def("eor", 11, 0, 0x0D);            // end of record character
    def("eof", 12, 0, 0x1B);            // end of file character
    def("reprint", 13, 0, 0x04);        // reprint line character
    def("dup", 14, 0, 0x01);            // duplicate last line character
    def("psc", 15, 0, 0x17);            // pause character
    def("abort", 16, 0, 0x03);          // abort character
    def("quit", 17, 0, 0x05);           // quit character
    def("bse", 18, 0, 0x08);            // backspace output character
    def("bell", 19, 0, 0x07);           // bell character
    def("type", 20, 0, 0x00);           // device type
    def("baud", 21, 0, 0x0F);           // baud rate code
    def("xon", 24, 0, 0x11);            // resume output character
    def("xoff", 25, 0, 0x13);           // stop output character
    def("tabc", 26, 0, 0x09);           // tab character
    def("tabs", 27, 0, 0x04);           // tab width
}

//-------------------------------------------------------------------------------------------------
// Function:     lower
// Description:  Lower case form of an ASCII letter.
// Parameter:    long c                           character
// Return:       long                             character in lower case
//-------------------------------------------------------------------------------------------------
static long lower(long c)
{
    if (c >= 'A' && c <= 'Z') {
        c = c + CASE_DIFF;
    }
    return c;
}

//-------------------------------------------------------------------------------------------------
// Function:     same_n
// Description:  Compares n characters of a with the whole zero-terminated b, ignoring case
//               (with upc set, input arrives in capitals).
// Parameter:    char *a                          text
//               long n                           length of the text
//               char *b                          name
// Return:       int                              1 if equal, else 0
//-------------------------------------------------------------------------------------------------
static int same_n(char *a, long n, char *b)
{
    long i;

    for (i = 0; i < n; i = i + 1) {
        if (b[i] == 0 || lower(a[i]) != lower(b[i])) {
            return 0;
        }
    }
    return b[n] == 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     lookup
// Description:  Finds an option name (n characters of s).
// Parameter:    char *s                          text
//               long n                           length of the name
// Return:       long                             index, or -1
//-------------------------------------------------------------------------------------------------
static long lookup(char *s, long n)
{
    long i;

    for (i = 0; i < g_n; i = i + 1) {
        if (same_n(s, n, g_name[i])) {
            return i;
        }
    }
    return -1;
}

//-------------------------------------------------------------------------------------------------
// Function:     hex
// Description:  Reads a hexadecimal value.
// Parameter:    char *s                          text
// Return:       long                             value, or -1 if s holds no hex digit or other
//                                                characters
//-------------------------------------------------------------------------------------------------
static long hex(char *s)
{
    long v;
    long d;
    long n;

    v = 0;
    n = 0;
    for (;;) {
        if (*s >= '0' && *s <= '9') {
            d = *s - '0';
        } else if (*s >= 'a' && *s <= 'f') {
            d = *s - 'a' + 10;
        } else if (*s >= 'A' && *s <= 'F') {
            d = *s - 'A' + 10;
        } else {
            break;
        }
        v = v * 16 + d;
        n = n + 1;
        s = s + 1;
    }
    if (n == 0 || *s != 0) {
        return -1;
    }
    return v;
}

//-------------------------------------------------------------------------------------------------
// Function:     put_hex2
// Description:  Writes a byte as two hexadecimal digits.
// Parameter:    long v                           byte
// Return:       -
//-------------------------------------------------------------------------------------------------
static void put_hex2(long v)
{
    char b[3];
    long d;

    d = (v >> 4) & 15;
    b[0] = (char)(d < 10 ? '0' + d : 'A' + d - 10);
    d = v & 15;
    b[1] = (char)(d < 10 ? '0' + d : 'A' + d - 10);
    b[2] = 0;
    put(b);
}

//-------------------------------------------------------------------------------------------------
// Function:     show
// Description:  Prints all options in tmode syntax.
// Parameter:    -
// Return:       -
//-------------------------------------------------------------------------------------------------
static void show(void)
{
    long i;
    long v;

    for (i = 0; i < g_n; i = i + 1) {
        v = g_opt[g_off[i]] & 255;
        if (i != 0) {
            put(" ");
        }
        if (g_flag[i]) {
            if (v == 0) {
                put("no");
            }
            put(g_name[i]);
        } else {
            put(g_name[i]);
            put("=");
            put_hex2(v);
        }
    }
    put_cr(PATH_OUT);
}

//-------------------------------------------------------------------------------------------------
// Function:     apply
// Description:  Processes one parameter.
// Parameter:    char *p                          parameter
// Return:       long                             0, or 1 for an unknown name or bad value
//-------------------------------------------------------------------------------------------------
static long apply(char *p)
{
    long n;
    long i;
    long v;
    long on;

    if (same_n(p, len(p), "normal")) {
        for (i = 0; i < g_n; i = i + 1) {
            g_opt[g_off[i]] = (char)g_def[i];
        }
        return 0;
    }
    n = 0;
    while (p[n] != 0 && p[n] != '=') {
        n = n + 1;
    }
    on = 1;
    i = lookup(p, n);
    if (i < 0 && n > 2 && lower(p[0]) == 'n' && lower(p[1]) == 'o') {
        i = lookup(p + 2, n - 2);
        on = 0;
        if (i >= 0 && g_flag[i] == 0) {
            i = -1;             // "no" only for flags
        }
    }
    if (i < 0) {
        err("unknown parameter ", p);
        return 1;
    }
    if (p[n] == '=') {
        if (g_flag[i]) {
            err("no value allowed for ", p);
            return 1;
        }
        v = hex(p + n + 1);
        if (v < 0 || v > 255) {
            err("bad value in ", p);
            return 1;
        }
        g_opt[g_off[i]] = (char)v;
    } else if (g_flag[i]) {
        g_opt[g_off[i]] = (char)on;
    } else {
        g_opt[g_off[i]] = (char)g_def[i];
    }
    return 0;
}

#ifdef Q9_XMODE
#define DESC_TYPE       0x12        // module header: type byte
#define TYPE_DEVDESC    0x0F        // module type: device descriptor
#define DESC_OPT        0x48        // option table of an SCF descriptor
#define OPT_LEN         28          // length of that table

//-------------------------------------------------------------------------------------------------
// Function:     main (xmode)
// Description:  Links the descriptor, changes or shows its options.
// Parameter:    int argc                         number of arguments
//               char **argv                      device, parameters
// Return:       int                              0, or 1 on an error
//-------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
    long mod;
    long i;
    long bad;
    char *a;
    char *h;

    table();
    if (argc < 2) {
        put("Syntax:   xmode <device> [<param> ...]");
        put_cr(PATH_OUT);
        put("Function: show or change the default options of a device");
        put_cr(PATH_OUT);
        return 0;
    }
    a = argv[1];
    if (a[0] == '/') {
        a = a + 1;
    }
    mod = q9_link(a, MOD_ANY);
    if (mod < 0) {
        err("xmode: no such device descriptor ", argv[1]);
        return 1;
    }
    h = (char *) mod;
    if ((h[DESC_TYPE] & 255) != TYPE_DEVDESC || (h[DESC_OPT] & 255) != CLASS_SCF) {
        err("xmode: not an SCF device descriptor: ", argv[1]);
        q9_unlink(mod);
        return 1;
    }
    for (i = 0; i < OPT_LEN; i = i + 1) {
        g_opt[i] = h[DESC_OPT + i];
    }
    bad = 0;
    for (i = 2; i < argc; i = i + 1) {
        bad = bad + apply(argv[i]);
    }
    if (bad == 0 && argc > 2) {
        for (i = 0; i < OPT_LEN; i = i + 1) {
            h[DESC_OPT + i] = g_opt[i];
        }
    }
    if (argc == 2) {
        show();
    }
    q9_unlink(mod);
    return bad != 0;
}
#else
//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Reads the options of the path, applies the parameters or shows the options.
// Parameter:    int argc                         number of arguments
//               char **argv                      [-w=<path>] parameters
// Return:       int                              0, or 1 on an error
//-------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
    long path;
    long i;
    long first;
    long bad;
    long changed;
    char *a;

    table();
    path = 0;
    first = 1;
    if (argc > 1) {
        a = argv[1];
        if (a[0] == '-' && lower(a[1]) == 'w' && a[2] == '=') {
            path = hex(a + 3);
            if (path < 0) {
                err("tmode: bad path in ", a);
                return 1;
            }
            first = 2;
        } else if (a[0] == '-') {
            put("Syntax:   tmode [-w=<path>] [<param> ...]");
            put_cr(PATH_OUT);
            put("Function: show or change the options of a terminal path");
            put_cr(PATH_OUT);
            return 0;
        }
    }
    if (q9_getopt(path, g_opt) < 0) {
        err("tmode: can't read the options of the path", "");
        return 1;
    }
    if ((g_opt[OPT_CLASS] & 255) != CLASS_SCF) {
        err("tmode: not an SCF path", "");
        return 1;
    }
    bad = 0;
    changed = 0;
    for (i = first; i < argc; i = i + 1) {
        bad = bad + apply(argv[i]);
        changed = 1;
    }
    if (bad != 0) {
        return 1;
    }
    if (changed == 0) {
        show();
        return 0;
    }
    if (q9_setopt(path, g_opt) < 0) {
        err("tmode: can't set the options of the path", "");
        return 1;
    }
    return 0;
}
#endif
