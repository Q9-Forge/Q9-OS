//-------------------------------------------------------------------------------------------------
// File:         q9wm.c
//
// Description:  Window file manager of the Q9-System (module q9wm): one path per bitmap of the
//               graphics device, a console path and a directory of the bitmaps. Paths, character
//               input and output, GetStat and SetStat. Entered through q9wm_68k_entry.a as
//               q9wm_dispatch(). Behaviour: docs/spec.md.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-15| 0.10| Initial version                                                          | cla
// 26-12-17| 0.11| QSS_KbdPath and QSS_KeyIn instead of QSS_KbdRun; wm_has_path            | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Design:
//   - All state lives in the path descriptor and the static storage of the graphics device; the
//     module has no data of its own and is re-entrant.
//   - The layout of that static storage is known only to q9wm_gs.c; the keyboard input is in
//     q9wm_kbd.c.
//   - No multiply, divide or globals, so the module needs no run-time helpers.
//   - The "target" of a path is its bitmap block, on the console path the device static storage.

#include "q9wm.h"

#define BITS_PER_BYTE_SHIFT 3       // bits to bytes
#define CENTURY             100     // year modulo CENTURY in a date
#define TIME_GREGORIAN      0       // Q$Time: date and time as yymmdd/hhmmss
#define DATE_YEAR_SHIFT     16      // Q$Time: year in the high word of D1
#define DATE_MONTH_SHIFT    8       // Q$Time: month in the second byte of D1
#define TIME_HOUR_SHIFT     16      // Q$Time: hour in the third byte of D0
#define TIME_MIN_SHIFT      8       // Q$Time: minute in the second byte of D0
#define OWNER_LOW_GROUP     1       // PD_USER: low byte of the group
#define OWNER_LOW_USER      3       // PD_USER: low byte of the user
#define BYTE_SHIFT          8       // one byte

//-------------------------------------------------------------------------------------------------
// Function:     mul16
// Description:  Product of two 16-bit numbers by shifting and adding (no run-time helper).
// Parameter:    uint32_t a                       first factor (< 65536)
//               uint32_t b                       second factor (< 65536)
// Return:       uint32_t                         a * b
//-------------------------------------------------------------------------------------------------
static uint32_t mul16(uint32_t a, uint32_t b)
{
    uint32_t r;

    r = 0;
    while (b != 0) {
        if ((b & 1) != 0) {
            r = r + a;
        }
        a = a << 1;
        b = b >> 1;
    }
    return r;
}

//-------------------------------------------------------------------------------------------------
// Function:     mod_small
// Description:  Remainder of a division by subtraction, for small quotients.
// Parameter:    uint32_t a                       dividend
//               uint32_t m                       divisor, not 0
// Return:       uint32_t                         a modulo m
//-------------------------------------------------------------------------------------------------
static uint32_t mod_small(uint32_t a, uint32_t m)
{
    while (a >= m) {
        a = a - m;
    }
    return a;
}

//-------------------------------------------------------------------------------------------------
// Function:     errcode
// Description:  Turn a negative driver result into a positive error code.
// Parameter:    int32_t r                        driver result (< 0)
// Return:       int32_t                          error code 1..65535
//-------------------------------------------------------------------------------------------------
static int32_t errcode(int32_t r)
{
    return r & DRV_ERR_MASK;
}

//-------------------------------------------------------------------------------------------------
// Function:     dev_stat
// Description:  Static storage of the graphics device of a path.
// Parameter:    struct wm_ctx *c                 call context
// Return:       uint32_t                         device static storage
//-------------------------------------------------------------------------------------------------
static uint32_t dev_stat(struct wm_ctx *c)
{
    return L(L(c->pd + PD_DEV) + V_STAT);
}

//-------------------------------------------------------------------------------------------------
// Function:     target
// Description:  Target of a path: its bitmap block, else the device static storage.
// Parameter:    struct wm_ctx *c                 call context
// Return:       uint32_t                         target
//-------------------------------------------------------------------------------------------------
static uint32_t target(struct wm_ctx *c)
{
    uint32_t bm;

    bm = L(c->pd + PD_BM);
    if (bm != 0) {
        return bm;
    }
    return dev_stat(c);
}

//-------------------------------------------------------------------------------------------------
// Function:     drv
// Description:  Call one entry of the graphics driver (A2 = device static storage).
// Parameter:    struct wm_ctx *c                 call context
//               int32_t slot                     D_READ, D_WRITE, D_GETSTAT or D_SETSTAT
//               int32_t arg                      character or status code
// Return:       int32_t                          >= 0 on success (read: the character), < 0 on
//                                                error with the error code in the low word
//-------------------------------------------------------------------------------------------------
static int32_t drv(struct wm_ctx *c, int32_t slot, int32_t arg)
{
    uint32_t dev;
    uint32_t mod;
    uint32_t tab;

    dev = L(c->pd + PD_DEV);
    mod = L(dev + V_DRIV);
    tab = mod + L(mod + M_EXEC);
    return q9wm_drvcall(mod + W(tab + slot), c->pd, L(dev + V_STAT), arg,
                        c->proc, c->regs, c->glob);
}

//-------------------------------------------------------------------------------------------------
// Function:     drv_code
// Description:  Send a status code of q9wm's own to the driver. The code goes in D0 and, for the
//               time of the call, in cD1 of the caller's frame (spec 11).
// Parameter:    struct wm_ctx *c                 call context
//               uint32_t code                    status code
// Return:       int32_t                          0, or the error code; an unknown code is no
//                                                error
//-------------------------------------------------------------------------------------------------
static int32_t drv_code(struct wm_ctx *c, uint32_t code)
{
    uint32_t saved;
    int32_t r;

    saved = L(c->regs + R_D1);
    L(c->regs + R_D1) = code;
    r = drv(c, D_SETSTAT, (int32_t)code);
    L(c->regs + R_D1) = saved;
    if (r < 0 && errcode(r) != Q9_ERR_UNKSVC) {
        return errcode(r);
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     wm_send
// Description:  Send a signal to a process; errors (process gone) are ignored.
// Parameter:    uint32_t pid                     process id, 0 = nobody
//               uint32_t sig                     signal code
// Return:       -
//-------------------------------------------------------------------------------------------------
void wm_send(uint32_t pid, uint32_t sig)
{
    uint32_t r[K_REGS];

    if (pid == 0) {
        return;
    }
    r[K_D0] = pid;
    r[K_D1] = sig;
    q9wm_k_send(r);
}

//-------------------------------------------------------------------------------------------------
// Function:     wm_sleep
// Description:  Sleep until a signal arrives.
// Parameter:    struct wm_ctx *c                 call context
// Return:       int32_t                          0 after a wake-up, else the signal received
//-------------------------------------------------------------------------------------------------
int32_t wm_sleep(struct wm_ctx *c)
{
    uint32_t r[K_REGS];

    r[K_D0] = 0;
    q9wm_k_sleep(r);
    return W(c->proc + P_SIGNAL);
}

//-------------------------------------------------------------------------------------------------
// Function:     release
// Description:  Give up the target of the path if this process uses it.
// Parameter:    struct wm_ctx *c                 call context
// Return:       -
//-------------------------------------------------------------------------------------------------
static void release(struct wm_ctx *c)
{
    uint32_t t;

    t = target(c);
    if (gs_busy(t) == W(c->pd + PD_CPR)) {
        gs_set_busy(t, 0);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     acquire
// Description:  Make this process the user of the target of the path, waiting in the I/O queue of
//               the current user if necessary (spec 3.5).
// Parameter:    struct wm_ctx *c                 call context
// Return:       int32_t                          0, or the signal that ended a wait
//-------------------------------------------------------------------------------------------------
static int32_t acquire(struct wm_ctx *c)
{
    uint32_t t;
    uint32_t pid;
    uint32_t user;
    uint32_t sig;
    uint32_t r[K_REGS];

    t = target(c);
    pid = W(c->pd + PD_CPR);
    for (;;) {
        user = gs_busy(t);
        if (user == 0) {
            gs_claim(t, pid, c->pd);
            return 0;
        }
        if (user == pid) {
            return 0;
        }
        r[K_D0] = user;
        q9wm_k_ioqu(r);
        sig = W(c->proc + P_SIGNAL);
        if (sig != 0) {
            return (int32_t)sig;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     getch
// Description:  Read one character through the driver; blocks there. Reading restarts the page
//               pause.
// Parameter:    struct wm_ctx *c                 call context
// Return:       int32_t                          character 0..255, or < 0 with the error code in
//                                                the low word
//-------------------------------------------------------------------------------------------------
static int32_t getch(struct wm_ctx *c)
{
    uint32_t t;

    t = target(c);
    gs_set_line(t, B(c->pd + PD_PAG));
    gs_clear_wake(t);
    return drv(c, D_READ, 0);
}

//-------------------------------------------------------------------------------------------------
// Function:     putraw
// Description:  Send one character unchanged: to the driver on a bitmap path, to the keyboard
//               device on the console path.
// Parameter:    struct wm_ctx *c                 call context
//               uint32_t ch                      character
// Return:       int32_t                          0 on success, < 0 on error
//-------------------------------------------------------------------------------------------------
static int32_t putraw(struct wm_ctx *c, uint32_t ch)
{
    uint32_t bm;
    int32_t r;

    bm = L(c->pd + PD_BM);
    if (bm == 0) {
        r = kbd_conout(c, dev_stat(c), ch);
        if (r != 0) {
            return (int32_t)(DRV_ERR_FLAG | (uint32_t)r);
        }
        return 0;
    }
    gs_clear_wake(bm);
    r = drv(c, D_WRITE, (int32_t)ch);
    if (r < 0) {
        return r;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     waitkey
// Description:  Hold output until a key other than the pause character arrives; that key is
//               consumed.
// Parameter:    struct wm_ctx *c                 call context
// Return:       -
//-------------------------------------------------------------------------------------------------
static void waitkey(struct wm_ctx *c)
{
    int32_t r;

    for (;;) {
        r = getch(c);
        if (r < 0 || r != B(c->pd + PD_PSC)) {
            return;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     outch
// Description:  Send one character with line end handling (spec 5): a carriage return of program
//               output honours a requested pause and the page pause; every carriage return resets
//               the column and, in line mode, adds the line feed and the nulls.
// Parameter:    struct wm_ctx *c                 call context
//               uint32_t ch                      character
//               int32_t echo                     1 = echo of input (no pause), 0 = output
// Return:       int32_t                          0 on success, < 0 on error
//-------------------------------------------------------------------------------------------------
static int32_t outch(struct wm_ctx *c, uint32_t ch, int32_t echo)
{
    uint32_t t;
    uint32_t n;
    int32_t r;

    if (ch != CHAR_CR) {
        W(c->pd + PD_COL) = (uint16_t)(W(c->pd + PD_COL) + 1);
        return putraw(c, ch);
    }
    t = target(c);
    if (echo == 0) {
        if (gs_pause(t) != 0) {
            for (;;) {
                r = getch(c);
                if (r < 0 || r == B(c->pd + PD_PSC)) {
                    break;
                }
            }
            waitkey(c);
        } else if (B(c->pd + PD_PAU) != 0) {
            if (gs_count_line(t) == 0) {
                waitkey(c);
            }
        }
    }
    gs_set_pause(t, 0);
    r = putraw(c, CHAR_CR);
    if (r < 0) {
        return r;
    }
    W(c->pd + PD_COL) = 0;
    if (B(c->pd + PD_RAWF) != 0) {
        return 0;
    }
    if (B(c->pd + PD_ALF) != 0) {
        r = putraw(c, CHAR_LF);
        if (r < 0) {
            return r;
        }
    }
    n = B(c->pd + PD_NUL);
    while (n != 0) {
        r = putraw(c, 0);
        if (r < 0) {
            return r;
        }
        n = n - 1;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     echoch
// Description:  Echo an input character if the path has echo on; control characters other than
//               CR show as CHAR_CTL_ECHO.
// Parameter:    struct wm_ctx *c                 call context
//               uint32_t ch                      character
// Return:       -
//-------------------------------------------------------------------------------------------------
static void echoch(struct wm_ctx *c, uint32_t ch)
{
    if (B(c->pd + PD_EKO) == 0) {
        return;
    }
    if (ch < CHAR_SPACE && ch != CHAR_CR) {
        ch = CHAR_CTL_ECHO;
    }
    outch(c, ch, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     erase
// Description:  Remove the last echoed character from the screen (backspace echo).
// Parameter:    struct wm_ctx *c                 call context
// Return:       -
//-------------------------------------------------------------------------------------------------
static void erase(struct wm_ctx *c)
{
    uint32_t bse;

    if (B(c->pd + PD_EKO) == 0) {
        return;
    }
    bse = B(c->pd + PD_BSE);
    putraw(c, bse);
    if (B(c->pd + PD_BSO) != 0) {
        putraw(c, CHAR_SPACE);
        putraw(c, bse);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     upcase
// Description:  Fold a lower case letter to upper case if the path asks for it.
// Parameter:    uint32_t pd                      path descriptor
//               uint32_t ch                      character
// Return:       uint32_t                         the character, possibly folded
//-------------------------------------------------------------------------------------------------
static uint32_t upcase(uint32_t pd, uint32_t ch)
{
    if (B(pd + PD_UPC) != 0 && ch >= 'a' && ch <= 'z') {
        return ch - CASE_DIFF;
    }
    return ch;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_read
// Description:  Read: raw input of up to cD1 characters, ends at the end of record character; the
//               end of file character as first input gives Q9_ERR_EOF (spec 4.1).
// Parameter:    struct wm_ctx *c                 call context
// Return:       int32_t                          0 or error code; cD1 = characters read
//-------------------------------------------------------------------------------------------------
static int32_t do_read(struct wm_ctx *c)
{
    uint32_t max;
    uint32_t done;
    uint32_t buf;
    int32_t r;

    B(c->pd + PD_RAWF) = 1;
    max = L(c->regs + R_D1);
    if (max == 0) {
        return 0;
    }
    buf = L(c->regs + R_A0);
    done = 0;
    L(c->regs + R_D1) = 0;
    r = getch(c);
    if (r < 0) {
        return errcode(r);
    }
    if (r != 0 && r == B(c->pd + PD_EOF)) {
        return Q9_ERR_EOF;
    }
    for (;;) {
        B(buf + done) = (uint8_t)r;
        done = done + 1;
        L(c->regs + R_D1) = done;
        if (B(c->pd + PD_EKO) != 0) {
            outch(c, (uint32_t)r, 1);
        }
        if (done >= max) {
            return 0;
        }
        if (r != 0 && r == B(c->pd + PD_EOR)) {
            return 0;
        }
        r = getch(c);
        if (r < 0) {
            return errcode(r);
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     do_readln
// Description:  ReadLn: one edited line of up to cD1 characters (spec 4.2). The line is built in
//               the path buffer, which also keeps the previous line for the duplicate character.
// Parameter:    struct wm_ctx *c                 call context
// Return:       int32_t                          0 or error code; cD1 = characters returned,
//                                                including the end of record character
//-------------------------------------------------------------------------------------------------
static int32_t do_readln(struct wm_ctx *c)
{
    uint32_t pd;
    uint32_t max;
    uint32_t n;
    uint32_t i;
    uint32_t buf;
    uint32_t dst;
    uint32_t prev;
    uint32_t ch;
    int32_t r;

    pd = c->pd;
    B(pd + PD_RAWF) = 0;
    max = L(c->regs + R_D1);
    if (max == 0) {
        return 0;
    }
    if (max > PATH_BUF) {
        max = PATH_BUF;
    }
    buf = L(pd + PD_BUF);
    prev = W(pd + PD_MAX);
    n = 0;
    for (;;) {
        r = getch(c);
        if (r < 0) {
            B(buf + n) = CHAR_CR;
            L(c->regs + R_D1) = 0;
            return errcode(r);
        }
        ch = (uint32_t)r;
        if (ch != 0) {
            if (ch == B(pd + PD_EOR)) {
                B(buf + n) = (uint8_t)ch;
                echoch(c, CHAR_CR);
                W(pd + PD_MAX) = (uint16_t)n;
                n = n + 1;
                dst = L(c->regs + R_A0);
                for (i = 0; i < n; i = i + 1) {
                    B(dst + i) = B(buf + i);
                }
                L(c->regs + R_D1) = n;
                return 0;
            }
            if (ch == B(pd + PD_EOF)) {
                if (n == 0) {
                    L(c->regs + R_D1) = 0;
                    return Q9_ERR_EOF;
                }
            } else if (ch == B(pd + PD_BSP)) {
                if (n != 0) {
                    n = n - 1;
                    erase(c);
                }
                continue;
            } else if (ch == B(pd + PD_DEL) || ch == B(pd + PD_INT) || ch == B(pd + PD_QUT)) {
                if (n != 0 && B(pd + PD_DLO) != 0) {
                    echoch(c, CHAR_CR);
                    n = 0;
                }
                while (n != 0) {
                    n = n - 1;
                    erase(c);
                }
                continue;
            } else if (ch == B(pd + PD_RPR)) {
                echoch(c, CHAR_CR);
                for (i = 0; i < n; i = i + 1) {
                    echoch(c, B(buf + i));
                }
                continue;
            } else if (ch == B(pd + PD_DUP)) {
                while (n < prev && n + 1 < max) {
                    echoch(c, B(buf + n));
                    n = n + 1;
                }
                continue;
            } else if (ch == B(pd + PD_PSC)) {
                continue;
            }
        }
        if (n + 1 >= max) {
            outch(c, B(pd + PD_OVF), 1);
            continue;
        }
        ch = upcase(pd, ch);
        B(buf + n) = (uint8_t)ch;
        n = n + 1;
        echoch(c, ch);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     do_write
// Description:  Write and WritLn: output of up to cD1 characters (spec 5).
// Parameter:    struct wm_ctx *c                 call context
//               int32_t fmt                      1 = WritLn (upper case, tabs, stop after the end
//                                                of record character), 0 = Write
// Return:       int32_t                          0 or error code; cD1 = characters used
//-------------------------------------------------------------------------------------------------
static int32_t do_write(struct wm_ctx *c, int32_t fmt)
{
    uint32_t pd;
    uint32_t max;
    uint32_t done;
    uint32_t src;
    uint32_t tabs;
    uint32_t k;
    uint32_t ch;
    uint32_t out;
    int32_t r;

    pd = c->pd;
    if (fmt != 0) {
        B(pd + PD_RAWF) = 0;
    } else {
        B(pd + PD_RAWF) = 1;
    }
    max = L(c->regs + R_D1);
    src = L(c->regs + R_A0);
    done = 0;
    while (done < max) {
        ch = B(src + done);
        done = done + 1;
        out = ch;
        if (ch != 0 && fmt != 0) {
            out = upcase(pd, ch);
            if (out == B(pd + PD_TAB)) {
                tabs = B(pd + PD_TABS);
                k = 1;
                if (tabs != 0) {
                    k = tabs - mod_small(W(pd + PD_COL), tabs);
                }
                while (k != 0) {
                    r = outch(c, CHAR_SPACE, 0);
                    if (r < 0) {
                        L(c->regs + R_D1) = done;
                        return errcode(r);
                    }
                    k = k - 1;
                }
                continue;
            }
        }
        r = outch(c, out, 0);
        if (r < 0) {
            L(c->regs + R_D1) = done;
            return errcode(r);
        }
        if (ch != 0 && fmt != 0 && ch == B(pd + PD_EOR)) {
            break;
        }
    }
    L(c->regs + R_D1) = done;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_readdir
// Description:  Read on a directory path: the next used entry of the bitmap table as a
//               directory entry (spec 4.3).
// Parameter:    struct wm_ctx *c                 call context
// Return:       int32_t                          0 or Q9_ERR_EOF; cD1 = bytes copied
//-------------------------------------------------------------------------------------------------
static int32_t do_readdir(struct wm_ctx *c)
{
    uint32_t stat;
    uint32_t ix;
    uint32_t bm;
    uint32_t ent;
    uint32_t name;
    uint32_t i;
    uint32_t n;
    uint32_t dst;

    stat = dev_stat(c);
    ix = W(c->pd + PD_DIRIX);
    while (ix < GS_NBITMAP && gs_bitmap(stat, ix) == 0) {
        ix = ix + 1;
    }
    if (ix >= GS_NBITMAP) {
        W(c->pd + PD_DIRIX) = (uint16_t)ix;
        L(c->regs + R_D1) = 0;
        return Q9_ERR_EOF;
    }
    bm = gs_bitmap(stat, ix);
    ent = L(c->pd + PD_BUF);
    name = gs_bm_name(bm);
    n = 0;
    while (n < DIR_NAME_MAX && B(name + n) != 0) {
        B(ent + n) = B(name + n);
        n = n + 1;
    }
    if (n != 0) {
        B(ent + n - 1) = (uint8_t)(B(ent + n - 1) | DIR_LAST_BIT);
    }
    for (i = n; i < DIR_NAME_MAX; i = i + 1) {
        B(ent + i) = 0;
    }
    L(ent + DIR_FDADDR) = ix;
    W(c->pd + PD_DIRIX) = (uint16_t)(ix + 1);
    n = L(c->regs + R_D1);
    if (n > DIR_SIZE) {
        n = DIR_SIZE;
    }
    dst = L(c->regs + R_A0);
    for (i = 0; i < n; i = i + 1) {
        B(dst + i) = B(ent + i);
    }
    L(c->regs + R_D1) = n;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     name_eq
// Description:  Compare a name of given length with a NUL-terminated name, ASCII letters without
//               regard to case.
// Parameter:    uint32_t a                       name (not terminated)
//               uint32_t len                     its length
//               uint32_t b                       NUL-terminated name
// Return:       int32_t                          1 if equal, else 0
//-------------------------------------------------------------------------------------------------
static int32_t name_eq(uint32_t a, uint32_t len, uint32_t b)
{
    uint32_t i;
    uint32_t x;
    uint32_t y;

    for (i = 0; i < len; i = i + 1) {
        x = B(a + i);
        y = B(b + i);
        if (x >= 'a' && x <= 'z') {
            x = x - CASE_DIFF;
        }
        if (y >= 'a' && y <= 'z') {
            y = y - CASE_DIFF;
        }
        if (x != y || y == 0) {
            return 0;
        }
    }
    return B(b + len) == 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     find_bitmap
// Description:  Search the bitmap table for a name.
// Parameter:    uint32_t stat                    device static storage
//               uint32_t name                    name
//               uint32_t len                     its length
// Return:       uint32_t                         index, or GS_NBITMAP if not found
//-------------------------------------------------------------------------------------------------
static uint32_t find_bitmap(uint32_t stat, uint32_t name, uint32_t len)
{
    uint32_t ix;
    uint32_t bm;

    for (ix = 0; ix < GS_NBITMAP; ix = ix + 1) {
        bm = gs_bitmap(stat, ix);
        if (bm != 0 && name_eq(name, len, gs_bm_name(bm)) != 0) {
            return ix;
        }
    }
    return GS_NBITMAP;
}

//-------------------------------------------------------------------------------------------------
// Function:     bm_size
// Description:  Size of a bitmap in bytes: bytes per row times rows.
// Parameter:    uint32_t bm                      bitmap block
// Return:       uint32_t                         size
//-------------------------------------------------------------------------------------------------
static uint32_t bm_size(uint32_t bm)
{
    uint32_t row;

    row = mul16(gs_bm_cols(bm), gs_bm_bpp(bm)) >> BITS_PER_BYTE_SHIFT;
    return mul16(row & 0xFFFF, gs_bm_rows(bm));
}

//-------------------------------------------------------------------------------------------------
// Function:     free_buf
// Description:  Return the path buffer.
// Parameter:    struct wm_ctx *c                 call context
// Return:       -
//-------------------------------------------------------------------------------------------------
static void free_buf(struct wm_ctx *c)
{
    uint32_t r[K_REGS];

    if (L(c->pd + PD_BUF) != 0) {
        r[K_D0] = PATH_BUF;
        r[K_A2] = L(c->pd + PD_BUF);
        q9wm_k_srtmem(r);
        L(c->pd + PD_BUF) = 0;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     do_open
// Description:  Create and Open: console path, bitmap path or directory path (spec 3).
// Parameter:    struct wm_ctx *c                 call context (cA0 = path list)
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
static int32_t do_open(struct wm_ctx *c)
{
    uint32_t pd;
    uint32_t stat;
    uint32_t bm;
    uint32_t ix;
    uint32_t name;
    uint32_t len;
    uint32_t delim;
    uint32_t i;
    uint32_t r[K_REGS];
    int32_t e;

    pd = c->pd;
    stat = dev_stat(c);
    L(pd + PD_TBL) = L(pd + PD_DEV);
    L(pd + PD_BUF) = 0;
    L(pd + PD_DV2) = 0;
    W(pd + PD_MAX) = 0;
    W(pd + PD_COL) = 0;
    for (i = PD_BMIX; i < PD_FIELDS_END; i = i + 1) {
        B(pd + i) = 0;
    }
    W(pd + PD_BMIX) = BMIX_NONE;

    r[K_A0] = L(c->regs + R_A0);
    e = q9wm_k_prsnam(r);
    if (e != 0) {
        return e;
    }
    delim = r[K_D0] & 0xFF;
    bm = 0;
    ix = 0;
    if (delim == '/') {
        name = r[K_A1] + 1;
        r[K_A0] = r[K_A1];
        e = q9wm_k_prsnam(r);
        if (e != 0) {
            return e;
        }
        len = r[K_D1] & 0xFFFF;
        delim = r[K_D0] & 0xFF;
        if (len > DIR_NAME_MAX || (delim != 0 && delim != CHAR_CR && delim != CHAR_SPACE)) {
            return Q9_ERR_BNAM;
        }
        ix = find_bitmap(stat, name, len);
        if (ix >= GS_NBITMAP) {
            return Q9_ERR_BM_NOTFOUND;
        }
        bm = gs_bitmap(stat, ix);
    } else if ((B(pd + PD_MOD) & MODE_DIR) == 0 && (B(pd + PD_MOD) & MODE_RW) == 0) {
        return Q9_ERR_BMODE;
    }

    r[K_D0] = PATH_BUF;
    e = q9wm_k_srqmem(r);
    if (e != 0) {
        return e;
    }
    L(pd + PD_BUF) = r[K_A2];
    B(r[K_A2]) = CHAR_CR;

    if (bm == 0 && (B(pd + PD_MOD) & MODE_DIR) != 0) {
        W(pd + PD_DIRIX) = 0;
        return 0;
    }
    if (bm != 0) {
        W(pd + PD_BMIX) = (uint16_t)ix;
        L(pd + PD_BM) = bm;
        W(pd + PD_ATTR) = (uint16_t)gs_bm_attr(bm);
        W(pd + PD_OWNER) = (uint16_t)gs_bm_owner(bm);
        for (i = 0; i < DATE_LEN; i = i + 1) {
            B(pd + PD_DATE + i) = B(gs_bm_date(bm) + i);
        }
        L(pd + PD_SIZE) = bm_size(bm);
    }
    gs_set_line(target(c), B(pd + PD_PAG));
    e = drv_code(c, SS_OPEN);
    if (e != 0) {
        free_buf(c);
        return e;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     wm_has_path
// Description:  Tell whether a process still holds a system path.
// Parameter:    uint32_t proc                    process descriptor
//               uint32_t pdnum                   system path number
// Return:       int32_t                          1 if one of its path slots holds it, else 0
//-------------------------------------------------------------------------------------------------
int32_t wm_has_path(uint32_t proc, uint32_t pdnum)
{
    uint32_t i;

    for (i = 0; i < P_PATH_BYTES; i = i + 2) {
        if ((W(proc + P_PATH + i) & P_PATH_MASK) == pdnum) {
            return 1;
        }
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     pass_owner
// Description:  On close, hand the ownership of a target to the parent if the path was inherited
//               and the parent still holds it, else clear it (spec 3.4).
// Parameter:    struct wm_ctx *c                 call context
//               uint32_t t                       target (0: nothing to do)
// Return:       -
//-------------------------------------------------------------------------------------------------
static void pass_owner(struct wm_ctx *c, uint32_t t)
{
    uint32_t parent;
    uint32_t next;
    uint32_t r[K_REGS];

    if (t == 0 || gs_owner(t) != W(c->pd + PD_CPR)) {
        return;
    }
    next = 0;
    if (W(c->pd + PD_COUNT) != 0) {
        parent = W(c->proc + P_PID);
        r[K_D0] = parent;
        if (q9wm_k_gprocp(r) == 0 && wm_has_path(r[K_A1], W(c->pd + PD_PD)) != 0) {
            next = parent;
        }
    }
    gs_set_owner(t, next);
}

//-------------------------------------------------------------------------------------------------
// Function:     do_close
// Description:  Close: called on every close of the path (spec 3.4).
// Parameter:    struct wm_ctx *c                 call context
// Return:       int32_t                          0
//-------------------------------------------------------------------------------------------------
static int32_t do_close(struct wm_ctx *c)
{
    uint32_t dv2;

    if (wm_has_path(c->proc, W(c->pd + PD_PD)) == 0) {
        drv_code(c, SS_RELEA);
        drv_code(c, SS_CLOSE);
        pass_owner(c, target(c));
        dv2 = L(c->pd + PD_DV2);
        if (dv2 != 0) {
            pass_owner(c, L(dv2 + V_STAT));
        }
    }
    if (W(c->pd + PD_COUNT) == 0) {
        free_buf(c);
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     fd_out
// Description:  Copy a file descriptor built in the path buffer to the caller.
// Parameter:    struct wm_ctx *c                 call context
//               uint32_t n                       bytes to copy
// Return:       -
//-------------------------------------------------------------------------------------------------
static void fd_out(struct wm_ctx *c, uint32_t n)
{
    uint32_t src;
    uint32_t dst;
    uint32_t i;

    src = L(c->pd + PD_BUF);
    dst = L(c->regs + R_A0);
    for (i = 0; i < n; i = i + 1) {
        B(dst + i) = B(src + i);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     fd_build
// Description:  Build a file descriptor in the path buffer (spec 7.1); the rest of the buffer is
//               cleared.
// Parameter:    struct wm_ctx *c                 call context
//               uint32_t attr                    attribute word
//               uint32_t owner                   owner word
//               uint32_t date                    address of yy mm dd hh mm ss
//               uint32_t size                    size in bytes
// Return:       -
//-------------------------------------------------------------------------------------------------
static void fd_build(struct wm_ctx *c, uint32_t attr, uint32_t owner, uint32_t date, uint32_t size)
{
    uint32_t fd;
    uint32_t i;

    fd = L(c->pd + PD_BUF);
    for (i = 0; i < PATH_BUF; i = i + 1) {
        B(fd + i) = 0;
    }
    B(fd + FD_ATT) = (uint8_t)attr;
    B(fd + FD_OWN) = (uint8_t)(owner >> BYTE_SHIFT);
    B(fd + FD_OWN + 1) = (uint8_t)owner;
    for (i = 0; i < FD_DAT_LEN; i = i + 1) {
        B(fd + FD_DAT + i) = B(date + i);
    }
    B(fd + FD_LNK) = FD_LINKS;
    B(fd + FD_SIZ) = (uint8_t)(size >> 24);
    B(fd + FD_SIZ + 1) = (uint8_t)(size >> 16);
    B(fd + FD_SIZ + 2) = (uint8_t)(size >> 8);
    B(fd + FD_SIZ + 3) = (uint8_t)size;
    for (i = 0; i < FD_CREAT_LEN; i = i + 1) {
        B(fd + FD_CREAT + i) = B(date + i);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     stat_fd
// Description:  GetStat QSS_FD: file descriptor of the path's bitmap, cD2 bytes to cA0.
// Parameter:    struct wm_ctx *c                 call context
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
static int32_t stat_fd(struct wm_ctx *c)
{
    int32_t n;

    n = (int16_t)W(c->regs + R_D2 + R_LOW_WORD);
    if (n <= 0) {
        return 0;
    }
    if (n > PATH_BUF) {
        return Q9_ERR_BMODE;
    }
    fd_build(c, W(c->pd + PD_ATTR), W(c->pd + PD_OWNER), c->pd + PD_DATE, L(c->pd + PD_SIZE));
    fd_out(c, (uint32_t)n);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     stat_fdinf
// Description:  GetStat QSS_FDInf: file descriptor of the bitmap with index cD3 to cA0.
// Parameter:    struct wm_ctx *c                 call context
// Return:       int32_t                          0 or Q9_ERR_BM_NOTFOUND
//-------------------------------------------------------------------------------------------------
static int32_t stat_fdinf(struct wm_ctx *c)
{
    uint32_t bm;

    bm = gs_bitmap(dev_stat(c), W(c->regs + R_D3 + R_LOW_WORD));
    if (bm == 0) {
        return Q9_ERR_BM_NOTFOUND;
    }
    fd_build(c, gs_bm_attr(bm), gs_bm_owner(bm), gs_bm_date(bm), bm_size(bm));
    fd_out(c, FD_SIZE);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_getstat
// Description:  GetStat (spec 7).
// Parameter:    struct wm_ctx *c                 call context (cD1 = code)
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
static int32_t do_getstat(struct wm_ctx *c)
{
    uint32_t code;
    int32_t r;

    code = W(c->regs + R_D1 + R_LOW_WORD);
    if (code == SS_OPT) {
        return 0;
    }
    if (code == SS_FD) {
        return stat_fd(c);
    }
    if (code == SS_FDINF) {
        return stat_fdinf(c);
    }
    if (code >= SS_AUXKBD && code <= SS_AUXPUT) {
        return kbd_aux(c, dev_stat(c), code);
    }
    r = drv(c, D_GETSTAT, (int32_t)code);
    if (r < 0) {
        return errcode(r);
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     crbm
// Description:  SetStat QSS_CrBm: check the name, let the driver create the bitmap, then fill in
//               attributes, owner and creation date (spec 8.1).
// Parameter:    struct wm_ctx *c                 call context (cA0 = parameter block, cD2 =
//                                                attributes)
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
static int32_t crbm(struct wm_ctx *c)
{
    uint32_t stat;
    uint32_t par;
    uint32_t name;
    uint32_t len;
    uint32_t bm;
    uint32_t date;
    uint32_t r[K_REGS];
    int32_t e;

    stat = dev_stat(c);
    par = L(c->regs + R_A0);
    name = L(par + CRBM_PAR_NAME);
    len = 0;
    while (B(name + len) != 0) {
        len = len + 1;
        if (len > DIR_NAME_MAX) {
            return Q9_ERR_BNAM;
        }
    }
    if (find_bitmap(stat, name, len) < GS_NBITMAP) {
        return Q9_ERR_BM_EXISTS;
    }
    e = drv(c, D_SETSTAT, SS_CRBM);
    bm = L(c->regs + R_A0);
    L(c->regs + R_A0) = par;
    if (e < 0) {
        return errcode(e);
    }
    gs_set_bm_attr(bm, W(c->regs + R_D2 + R_LOW_WORD));
    gs_set_bm_owner(bm, (B(c->pd + PD_USER + OWNER_LOW_GROUP) << BYTE_SHIFT) |
                        B(c->pd + PD_USER + OWNER_LOW_USER));
    r[K_D0] = TIME_GREGORIAN;
    if (q9wm_k_time(r) == 0) {
        date = gs_bm_date(bm);
        B(date) = (uint8_t)mod_small(r[K_D1] >> DATE_YEAR_SHIFT, CENTURY);
        B(date + 1) = (uint8_t)(r[K_D1] >> DATE_MONTH_SHIFT);
        B(date + 2) = (uint8_t)r[K_D1];
        B(date + 3) = (uint8_t)(r[K_D0] >> TIME_HOUR_SHIFT);
        B(date + 4) = (uint8_t)(r[K_D0] >> TIME_MIN_SHIFT);
        B(date + 5) = (uint8_t)r[K_D0];
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_setstat
// Description:  SetStat (spec 8). On a bitmap path the caller first becomes owner of the bitmap.
// Parameter:    struct wm_ctx *c                 call context (cD1 = code)
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
static int32_t do_setstat(struct wm_ctx *c)
{
    uint32_t pd;
    uint32_t code;
    uint32_t src;
    uint32_t i;
    int32_t r;

    pd = c->pd;
    if (L(pd + PD_BM) != 0) {
        gs_set_owner(L(pd + PD_BM), W(pd + PD_CPR));
    }
    code = W(c->regs + R_D1 + R_LOW_WORD);
    if (code == SS_CRBM) {
        return crbm(c);
    }
    if (code == SS_SETKEY) {
        return kbd_setkey(c, dev_stat(c));
    }
    if (code == SS_KBDPATH) {
        return kbd_path(c, dev_stat(c));
    }
    if (code == SS_KEYIN) {
        return kbd_keyin(c, dev_stat(c));
    }
    if (code == SS_OPT) {
        src = L(c->regs + R_A0);
        for (i = 0; i < OPT_COPY; i = i + 1) {
            B(pd + PD_OPT + i) = B(src + i);
        }
        gs_set_chars(target(c), pd);
        r = drv(c, D_SETSTAT, SS_OPT);
        if (r < 0 && errcode(r) != Q9_ERR_UNKSVC) {
            return errcode(r);
        }
        return 0;
    }
    r = drv(c, D_SETSTAT, (int32_t)code);
    if (r < 0) {
        return errcode(r);
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9wm_dispatch
// Description:  File manager entry, called from q9wm_68k_entry.a. Transfers run with the target
//               claimed, so the output of two processes does not interleave within a call.
// Parameter:    int32_t op                       entry number OP_CREATE .. OP_CLOSE
//               uint32_t pd                      path descriptor
//               uint32_t proc                    process descriptor of the caller
//               uint32_t regs                    register frame of the caller
//               uint32_t glob                    system globals
// Return:       int32_t                          0 on success, else the error code
//-------------------------------------------------------------------------------------------------
int32_t q9wm_dispatch(int32_t op, uint32_t pd, uint32_t proc, uint32_t regs, uint32_t glob)
{
    struct wm_ctx ctx;
    int32_t e;

    ctx.pd = pd;
    ctx.proc = proc;
    ctx.regs = regs;
    ctx.glob = glob;

    if (op == OP_OPEN || op == OP_CREATE) {
        return do_open(&ctx);
    }
    if (op == OP_CLOSE) {
        return do_close(&ctx);
    }
    if (op == OP_GETSTAT) {
        return do_getstat(&ctx);
    }
    if (op == OP_SETSTAT) {
        return do_setstat(&ctx);
    }
    if (op == OP_SEEK) {
        return 0;
    }
    if (op == OP_MAKDIR || op == OP_CHGDIR) {
        return Q9_ERR_BPNAM;
    }
    if (op == OP_DELETE) {
        return Q9_ERR_BMODE;
    }
    if (op == OP_READ && (B(pd + PD_MOD) & MODE_DIR) != 0) {
        return do_readdir(&ctx);
    }
    if (op < OP_READ || op > OP_WRITLN) {
        return Q9_ERR_UNKSVC;
    }

    e = acquire(&ctx);
    if (e != 0) {
        return e;
    }
    if (op == OP_READ) {
        e = do_read(&ctx);
    } else if (op == OP_READLN) {
        e = do_readln(&ctx);
    } else if (op == OP_WRITE) {
        e = do_write(&ctx, 0);
    } else {
        e = do_write(&ctx, 1);
    }
    release(&ctx);
    return e;
}
