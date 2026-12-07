//-------------------------------------------------------------------------------------------------
// File:         tmode_x86.c
//
// Description:  Standalone Q9/x86 "tmode" command: displays or modifies SCF terminal path
//               options on stdin via Q$GetStt(SS_Opt) / Q$SetStt(SS_Opt).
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

#pragma GCC visibility push(hidden)

static int is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static void show_opts(const uint8_t *opt)
{
    q9_puts(Q9_PATH_STDOUT, "scf options:");
    q9_puts(Q9_PATH_STDOUT, opt[4] ? " echo" : " -echo");
    q9_puts(Q9_PATH_STDOUT, opt[5] ? " alf" : " -alf");
    q9_puts(Q9_PATH_STDOUT, opt[2] ? " bse" : " -bse");
    q9_puts(Q9_PATH_STDOUT, opt[1] ? " upc" : " -upc");
    q9_puts(Q9_PATH_STDOUT, " bsp=0x");
    q9_puthex8(Q9_PATH_STDOUT, opt[12]);
    q9_puts(Q9_PATH_STDOUT, " del=0x");
    q9_puthex8(Q9_PATH_STDOUT, opt[13]);
    q9_puts(Q9_PATH_STDOUT, " eor=0x");
    q9_puthex8(Q9_PATH_STDOUT, opt[14]);
    q9_puts(Q9_PATH_STDOUT, " eof=0x");
    q9_puthex8(Q9_PATH_STDOUT, opt[15]);
    q9_putln(Q9_PATH_STDOUT, "");
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    uint8_t opt[OPT_LEN];
    int32_t rc;
    int changed = 0;

    (void)state;
    rc = q9_getstat(Q9_PATH_STDIN, SS_OPT, opt);
    if (rc < 0) {
        q9_puts(Q9_PATH_STDERR, "tmode: Q$GetStt error ");
        q9_putu32(Q9_PATH_STDERR, (uint32_t)(-rc));
        q9_putln(Q9_PATH_STDERR, "");
        return 1;
    }

    if (fp != 0 && fp->params != 0 && fp->param_size > 0U) {
        uint32_t i = 0U;
        while (i < fp->param_size && fp->params[i] != '\0') {
            char tok[32];
            uint32_t n = 0U;

            while (i < fp->param_size && is_space(fp->params[i]))
                ++i;
            if (i >= fp->param_size || fp->params[i] == '\0')
                break;
            while (i < fp->param_size && fp->params[i] != '\0' && !is_space(fp->params[i]) &&
                   n + 1U < sizeof(tok))
                tok[n++] = fp->params[i++];
            tok[n] = '\0';

            if (q9_strieq(tok, "echo")) {
                opt[4] = 1U;
                changed = 1;
            } else if (q9_strieq(tok, "-echo")) {
                opt[4] = 0U;
                changed = 1;
            } else if (q9_strieq(tok, "alf")) {
                opt[5] = 1U;
                changed = 1;
            } else if (q9_strieq(tok, "-alf")) {
                opt[5] = 0U;
                changed = 1;
            } else if (q9_strieq(tok, "bse")) {
                opt[2] = 1U;
                changed = 1;
            } else if (q9_strieq(tok, "-bse")) {
                opt[2] = 0U;
                changed = 1;
            } else if (q9_strieq(tok, "upc")) {
                opt[1] = 1U;
                changed = 1;
            } else if (q9_strieq(tok, "-upc")) {
                opt[1] = 0U;
                changed = 1;
            } else {
                q9_puts(Q9_PATH_STDERR, "tmode: unknown option ");
                q9_putln(Q9_PATH_STDERR, tok);
                return 1;
            }
        }
    }

    if (changed) {
        rc = q9_setstat(Q9_PATH_STDIN, SS_OPT, opt);
        if (rc < 0) {
            q9_puts(Q9_PATH_STDERR, "tmode: Q$SetStt error ");
            q9_putu32(Q9_PATH_STDERR, (uint32_t)(-rc));
            q9_putln(Q9_PATH_STDERR, "");
            return 1;
        }
    } else {
        show_opts(opt);
    }
    return 0;
}

#pragma GCC visibility pop
