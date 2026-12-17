//-------------------------------------------------------------------------------------------------
// File:         wmtest.c
//
// Description:  Target test of the window file manager q9wm with the test driver q9wmtd
//               (docs/spec.md, section 14). Prints one line per check, "ok" or "FAIL", for
//               run_target_test.sh.
//               Usage: wmtest basic          paths, output, directory, file descriptors, AuxPut
//                      wmtest kbd            ReadLn of keys from q9kbd (run "q9kbd /g /term &"
//                                            first), then detach the keyboard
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
// 26-12-17| 0.11| setkey: name refused, QSS_KbdPath with a path of the test, busy, detach  | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <modes.h>
#include <signal.h>

#define DEV                 "/g"
#define SS_FD               0x0F
#define SS_FDINF            0x20
#define SS_CRBM             0x100
#define SS_SETKEY           0x10A
#define SS_KBDPATH          0x226
#define SS_TWND             0x104       // test driver: the path's bitmap gets the focus
#define SS_AUXRDY           0x222
#define SS_AUXPUT           0x224
#define SS_TDLOG            0x2F0       // test driver: output log of the path's target
#define ERR_UNKSVC          0xD0
#define ERR_BNAM            0xEB
#define ERR_NOTRDY          0xF6
#define ERR_DEVBSY          0xFA
#define ERR_BM_EXISTS       0x4100
#define ERR_BM_NOTFOUND     0x4102
#define R_D0                0           // register block of q9wm_calls.a
#define R_D1                1
#define R_D2                2
#define R_D3                3
#define R_A0                4
#define R_REGS              5
#define FD_SIZE             16
#define FD_LNK              8
#define FD_SIZ              9
#define DIR_SIZE            32
#define DIR_FDADDR          28
#define DIR_LAST_BIT        0x80
#define LOG_MAX             256
#define LINE_MAX            64
#define ATTR_TEST           0x1B
#define BM_COLS             64
#define BM_ROWS             32
#define BM_BPP              8
#define BM_BYTES            2048        // BM_COLS * BM_BPP / 8 * BM_ROWS
#define WAIT_TICKS          200         // wait for q9kbd to attach the keyboard
#define CHAR_CR             13

// q9wm_calls.a
int32_t wm_getstt(uint32_t *r);
int32_t wm_setstt(uint32_t *r);
int32_t wm_readln(uint32_t *r);
int32_t wm_writln(uint32_t *r);

static int fails;

//-------------------------------------------------------------------------------------------------
// Function:     check
// Description:  Print the result of one check.
// Parameter:    const char *what                 name of the check
//               int good                         non-zero if it passed
//               int32_t value                    value to show
// Return:       -
//-------------------------------------------------------------------------------------------------
static void check(const char *what, int good, int32_t value)
{
    if (good) {
        printf("ok    %s (%d)\n", what, (int)value);
    } else {
        printf("FAIL  %s (%d)\n", what, (int)value);
        fails = fails + 1;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     stat_call
// Description:  GetStat or SetStat with registers.
// Parameter:    path_id p                        path
//               uint32_t code                    status code
//               uint32_t d2                      D2
//               uint32_t d3                      D3
//               void *a0                         A0
//               int set                          1 = SetStat
//               uint32_t *d1                     receives D1 after the call (may be 0)
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
static int32_t stat_call(path_id p, uint32_t code, uint32_t d2, uint32_t d3, void *a0, int set,
                         uint32_t *d1)
{
    uint32_t r[R_REGS];
    int32_t e;

    r[R_D0] = (uint32_t)p;
    r[R_D1] = code;
    r[R_D2] = d2;
    r[R_D3] = d3;
    r[R_A0] = (uint32_t)a0;
    if (set) {
        e = wm_setstt(r);
    } else {
        e = wm_getstt(r);
    }
    if (e == 0 && d1 != 0) {
        *d1 = r[R_D1];
    }
    return e;
}

//-------------------------------------------------------------------------------------------------
// Function:     crbm
// Description:  Create a bitmap of the test size.
// Parameter:    path_id p                        path to the device
//               const char *name                 bitmap name
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
static int32_t crbm(path_id p, const char *name)
{
    uint16_t par[5];
    uint32_t a;

    a = (uint32_t)name;
    par[0] = BM_COLS;
    par[1] = BM_ROWS;
    par[2] = BM_BPP;
    par[3] = (uint16_t)(a >> 16);
    par[4] = (uint16_t)a;
    return stat_call(p, SS_CRBM, ATTR_TEST, 0, par, 1, 0);
}

//-------------------------------------------------------------------------------------------------
// Function:     show_log
// Description:  Print the output log of a path's target with control characters as \xx.
// Parameter:    path_id p                        path
//               char *out                        receives the log as text
// Return:       -
//-------------------------------------------------------------------------------------------------
static void show_log(path_id p, char *out)
{
    char buf[LOG_MAX];
    uint32_t n;
    uint32_t i;
    char *o;

    n = 0;
    stat_call(p, SS_TDLOG, LOG_MAX, 0, buf, 0, &n);
    o = out;
    for (i = 0; i < n; i = i + 1) {
        if ((unsigned char)buf[i] < ' ') {
            sprintf(o, "\\%02x", (unsigned)(unsigned char)buf[i]);
            o = o + 3;
        } else {
            *o = buf[i];
            o = o + 1;
        }
    }
    *o = 0;
    printf("      log: [%s]\n", out);
}

//-------------------------------------------------------------------------------------------------
// Function:     put_line
// Description:  Put a line back into the keyboard stream with QSS_AuxPut, character by character.
// Parameter:    path_id p                        path to the device
//               const char *s                    characters
// Return:       -
//-------------------------------------------------------------------------------------------------
static void put_line(path_id p, const char *s)
{
    while (*s != 0) {
        stat_call(p, SS_AUXPUT, (unsigned char)*s, 0, 0, 0, 0);
        s = s + 1;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     read_line
// Description:  ReadLn from a path.
// Parameter:    path_id p                        path
//               char *line                       receives the line without CR, NUL-terminated
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
static int32_t read_line(path_id p, char *line)
{
    uint32_t r[R_REGS];
    int32_t e;
    uint32_t n;

    r[R_D0] = (uint32_t)p;
    r[R_D1] = LINE_MAX - 1;
    r[R_A0] = (uint32_t)line;
    e = wm_readln(r);
    n = 0;
    if (e == 0) {
        n = r[R_D1];
    }
    if (n > 0 && line[n - 1] == CHAR_CR) {
        n = n - 1;
    }
    line[n] = 0;
    return e;
}

//-------------------------------------------------------------------------------------------------
// Function:     test_basic
// Description:  Paths, output, directory, file descriptors and AuxPut (spec 14, items 1 - 4).
// Parameter:    -
// Return:       -
//-------------------------------------------------------------------------------------------------
static void test_basic(void)
{
    path_id p0;
    path_id p1;
    path_id pd;
    path_id px;
    int32_t e;
    uint32_t n;
    uint32_t r[R_REGS];
    unsigned char ent[DIR_SIZE];
    unsigned char fd[FD_SIZE];
    char text[LOG_MAX * 3 + 1];
    char line[LINE_MAX];
    char name[DIR_SIZE + 1];
    int count;
    int i;
    uint32_t size;

    e = _os_open(DEV, S_IREAD | S_IWRITE, &p0);
    check("open console path " DEV, e == 0, e);
    e = crbm(p0, "Win1");
    check("create bitmap Win1", e == 0, e);
    e = crbm(p0, "win1");
    check("create win1 again gives BmExists", e == ERR_BM_EXISTS, e);
    e = crbm(p0, "abcdefghijklmnopqrstuvwxyz012");
    check("name of 29 characters gives BNam", e == ERR_BNAM, e);
    e = crbm(p0, "abcdefghijklmnopqrstuvwxyz01");
    check("name of 28 characters", e == 0, e);

    e = _os_open(DEV "/WIN1", S_IREAD | S_IWRITE, &p1);
    check("open /g/WIN1 (case ignored)", e == 0, e);
    e = _os_open(DEV "/nope", S_IREAD, &px);
    check("open unknown bitmap gives BmNotFound", e == ERR_BM_NOTFOUND, e);
    if (e == 0) {
        _os_close(px);
    }
    e = _os_open(DEV "/win1/x", S_IREAD, &px);
    check("open with a further element gives BNam", e == ERR_BNAM, e);
    if (e == 0) {
        _os_close(px);
    }

    show_log(p1, text);
    r[R_D0] = (uint32_t)p1;
    r[R_D1] = 8;
    r[R_A0] = (uint32_t)"Hel\tX\rzz";
    e = wm_writln(r);
    show_log(p1, text);
    check("WritLn expands the tab and adds LF", e == 0 && strcmp(text, "Hel X\\0d\\0a") == 0, e);
    n = 4;
    e = _os_write(p1, "raw\r", &n);
    show_log(p1, text);
    check("Write sends CR without LF", e == 0 && strcmp(text, "raw\\0d") == 0, e);

    e = _os_open(DEV, FAM_DIR | S_IREAD, &pd);
    check("open " DEV " as directory", e == 0, e);
    count = 0;
    for (;;) {
        n = DIR_SIZE;
        e = _os_read(pd, ent, &n);
        if (e != 0) {
            break;
        }
        for (i = 0; i < DIR_SIZE - 4 && ent[i] != 0; i = i + 1) {
            name[i] = (char)(ent[i] & ~DIR_LAST_BIT);
        }
        name[i] = 0;
        printf("      entry %d: %s\n", (int)ent[DIR_FDADDR + 3], name);
        count = count + 1;
    }
    check("directory lists 2 bitmaps", count == 2, count);
    _os_close(pd);

    e = stat_call(p1, SS_FD, FD_SIZE, 0, fd, 0, 0);
    size = ((uint32_t)fd[FD_SIZ] << 24) | ((uint32_t)fd[FD_SIZ + 1] << 16) |
           ((uint32_t)fd[FD_SIZ + 2] << 8) | fd[FD_SIZ + 3];
    check("SS_FD: attributes, link count 1, size", e == 0 && fd[0] == ATTR_TEST &&
          fd[FD_LNK] == 1 && size == BM_BYTES, (int32_t)size);
    e = stat_call(p0, SS_FDINF, 0, 0, fd, 0, 0);
    check("SS_FDInf index 0", e == 0 && fd[0] == ATTR_TEST, e);
    e = stat_call(p0, SS_FDINF, 0, 31, fd, 0, 0);
    check("SS_FDInf free index gives BmNotFound", e == ERR_BM_NOTFOUND, e);

    e = stat_call(p0, SS_AUXRDY, 0, 0, 0, 0, 0);
    check("SS_AuxRdy without data gives NotRdy", e == ERR_NOTRDY, e);
    put_line(p0, "ok\r");
    e = read_line(p0, line);
    check("AuxPut without focus goes to the console, ReadLn", e == 0 && strcmp(line, "ok") == 0, e);

    _os_close(p1);
    _os_close(p0);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_kbd
// Description:  Keys from q9kbd to the focus window, then detach the keyboard (spec 14, item 5).
// Parameter:    -
// Return:       -
//-------------------------------------------------------------------------------------------------
static void test_kbd(void)
{
    path_id p0;
    path_id p1;
    int32_t e;
    uint32_t ticks;
    char line[LINE_MAX];

    ticks = WAIT_TICKS;
    _os9_sleep(&ticks);
    e = _os_open(DEV, S_IREAD | S_IWRITE, &p0);
    check("open console path", e == 0, e);
    e = _os_open(DEV "/win1", S_IREAD | S_IWRITE, &p1);
    check("open /g/win1", e == 0, e);
    stat_call(p1, SS_TWND, 0, 0, 0, 1, 0);
    printf("type a line:\n");
    e = read_line(p1, line);
    check("ReadLn of keys from q9kbd", e == 0, e);
    printf("      got [%s]\n", line);
    e = stat_call(p0, SS_SETKEY, 0, 0, 0, 1, 0);
    check("detach the keyboard", e == 0, e);
    _os_close(p1);
    _os_close(p0);
}

//-------------------------------------------------------------------------------------------------
// Function:     test_setkey
// Description:  Attach and detach the keyboard without a reader ("setkey"), or detach a waiting
//               reader after a pause ("detach").
// Parameter:    int wait                         1 = wait for q9kbd first
// Return:       -
//-------------------------------------------------------------------------------------------------
static void test_setkey(int wait)
{
    path_id p0;
    path_id kb;
    int32_t e;
    uint32_t ticks;

    if (wait) {
        ticks = WAIT_TICKS;
        _os9_sleep(&ticks);
    }
    e = _os_open(DEV, S_IREAD | S_IWRITE, &p0);
    check("open console path", e == 0, e);
    if (!wait) {
        e = stat_call(p0, SS_SETKEY, 0, 0, "/term", 1, 0);
        check("QSS_SetKey with a device name gives UnkSvc", e == ERR_UNKSVC, e);
        e = _os_open("/term", S_IREAD | S_IWRITE, &kb);
        check("open /term in user state", e == 0, e);
        e = stat_call(p0, SS_KBDPATH, 0, (uint32_t)-1, (void *)(uint32_t)kb, 1, 0);
        check("QSS_KbdPath with the path of /term", e == 0, e);
        e = stat_call(p0, SS_KBDPATH, 0, (uint32_t)-1, (void *)(uint32_t)kb, 1, 0);
        check("second QSS_KbdPath while the reader runs gives DevBsy", e == ERR_DEVBSY, e);
        e = stat_call(p0, SS_SETKEY, 0, 0, 0, 1, 0);
        check("detach the keyboard (the reader itself)", e == 0, e);
        e = stat_call(p0, SS_KBDPATH, 0, (uint32_t)-1, (void *)(uint32_t)kb, 1, 0);
        check("QSS_KbdPath again after detaching", e == 0, e);
        _os_close(kb);
    }
    e = stat_call(p0, SS_SETKEY, 0, 0, 0, 1, 0);
    check("detach the keyboard", e == 0, e);
    _os_close(p0);
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Run the test given as argument.
// Parameter:    int argc                         argument count
//               char **argv                      arguments
// Return:       int                              number of failed checks
//-------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
    fails = 0;
    if (argc > 1 && strcmp(argv[1], "kbd") == 0) {
        test_kbd();
    } else if (argc > 1 && strcmp(argv[1], "setkey") == 0) {
        test_setkey(0);
    } else if (argc > 1 && strcmp(argv[1], "detach") == 0) {
        test_setkey(1);
    } else {
        test_basic();
    }
    printf("%d checks failed\n", fails);
    return fails;
}
