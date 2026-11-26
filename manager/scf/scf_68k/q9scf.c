//-------------------------------------------------------------------------------------------------
// File:         q9scf.c
//
// Description:  Terminal file manager of the Q9-System (module scf): line-oriented character I/O
//               with input editing on top of a serial driver. Entered through
//               q9scf_68k_entry.a as q9scf_dispatch().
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
// Design:
//   - All state lives in the path descriptor and the driver static storage; the module has no
//     data of its own and is re-entrant.
//   - Offsets shared with drivers and the I/O manager: docs/abi.md.
//   - No multiply, divide or globals, so the module needs no run-time helpers.
//   - Write has a fast path for plain characters straight to the driver.
//   - PD_TBL holds the device table entry; programs look up the terminal name through it.

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;

// Memory access at a 32-bit address. No outer parentheses: QCC rejects a parenthesised
// assignment target.
#define B(a) *(u8 *)(a)
#define W(a) *(u16 *)(a)
#define L(a) *(u32 *)(a)

// Q9 error numbers
#define Q9_ERR_BMODE    203         // bad mode (directory, delete)
#define Q9_ERR_UNKSVC   208         // unknown service or status code
#define Q9_ERR_EOF      211         // end of file character as first input
#define Q9_ERR_BPNAM    215         // bad path name (more than a device name)
#define Q9_ERR_HANGUP   220         // line dropped

// Register frame of the caller
#define R_D1            4
#define R_A0            32
#define R_LOW_WORD      2           // low word of a long register

// Process descriptor
#define P_ID            0           // process ID
#define P_PID           2           // parent process ID
#define P_STATE         28          // state bits
#define P_SIGNAL        38          // pending signal
#define P_PATH          360         // path table: 32 words, system path numbers
#define P_PATH_BYTES    64          // size of the path table
#define STATE_CONDEMNED 2           // P_STATE: process is being killed

// Device table entry
#define V_DRIV          0           // driver module
#define V_STAT          4           // static storage
#define V_DESC          8           // device descriptor module

// Module header
#define M_EXEC          48          // offset of the entry table

// Driver entry slots (byte offset into the entry table)
#define D_READ          2
#define D_WRITE         4
#define D_GETSTAT       6
#define D_SETSTAT       8

// Driver static storage
#define V_LPRC          4           // last process that used the device; gets keyboard signals
#define V_BUSY          6           // process using the device, 0 = free
#define V_WAKE          8           // process the driver wakes
#define V_PATHS         10          // list of open paths
#define V_DEV2          46          // static storage of the echo device
#define V_TYPE          50          // parity and format
#define V_LINE          51          // lines left until the page pause
#define V_PAUS          52          // pause requested by the driver
#define V_INTR          53          // interrupt character
#define V_QUIT          54          // abort character
#define V_PCHR          55          // pause character
#define V_XON           57          // flow control: resume
#define V_XOFF          58          // flow control: stop
#define V_HANGUP        70          // carrier lost, set by the driver

// Path descriptor: header
#define PD_PD           0           // system path number
#define PD_MOD          2           // access mode
#define PD_DEV          4           // device table entry
#define PD_CPR          8           // process using the path
#define PD_BUF          14          // line buffer
#define PD_PATHS        22          // next path of the device
#define PD_COUNT        26          // use count
// Path descriptor: work area of this file manager
#define PD_DV2          42          // device table entry of the echo device
#define PD_MAX          46          // length of the previous input line
#define PD_RAWF         48          // 1 = unformatted transfer
#define PD_LOST         50          // 1 = device hung up
// Path descriptor: options
#define PD_OPT          128         // start of the options
#define PD_UPC          129         // upper case only
#define PD_BSO          130         // backspace: blank and backspace again
#define PD_DLO          131         // delete line: new line instead of backspaces
#define PD_EKO          132         // echo
#define PD_ALF          133         // line feed after carriage return
#define PD_NUL          134         // nulls after a line end
#define PD_PAU          135         // page pause
#define PD_PAG          136         // lines per page
#define PD_BSP          137         // backspace character
#define PD_DEL          138         // delete line character
#define PD_EOR          139         // end of record character
#define PD_EOF          140         // end of file character
#define PD_RPR          141         // reprint line character
#define PD_DUP          142         // duplicate previous line character
#define PD_PSC          143         // pause character
#define PD_INT          144         // interrupt character
#define PD_QUT          145         // abort character
#define PD_BSE          146         // backspace echo character
#define PD_OVF          147         // line overflow character
#define PD_PAR          148         // word: parity and baud code
#define PD_D2P          150         // word: offset of the echo device name in the descriptor
#define PD_XON          152         // flow control: resume
#define PD_XOFF         153         // flow control: stop
#define PD_TAB          154         // tab character
#define PD_TABS         155         // tab width
#define PD_TBL          156         // device table entry (copy for name lookups)
#define PD_COL          160         // word: current output column

#define OPT_COPY        28          // option bytes a caller may set
#define LINE_MAX        256         // size of the line buffer
#define MODE_DIR        0x80        // PD_MOD: directory access
#define MODE_RW         3           // PD_MOD: read and write bits
#define CHAR_CR         13          // carriage return
#define CHAR_LF         10          // line feed
#define CHAR_SPACE      32          // blank; codes below are control characters
#define CASE_DIFF       32          // distance between lower and upper case letters
#define SIG_DEADLY_END  32          // signals below this number end a wait
#define SIG_ABORT       2           // returned when the process is being killed

// Status codes handed to the driver
#define SS_OPT          0           // path options
#define SS_RELEA        27          // a process lets go of the path
#define SS_OPEN         42          // path opened
#define SS_CLOSE        43          // last user of the path gone

// File manager entry numbers
#define OP_CREATE       0
#define OP_OPEN         1
#define OP_MAKDIR       2
#define OP_CHGDIR       3
#define OP_DELETE       4
#define OP_SEEK         5
#define OP_READ         6
#define OP_WRITE        7
#define OP_READLN       8
#define OP_WRITLN       9
#define OP_GETSTAT      10
#define OP_SETSTAT      11
#define OP_CLOSE        12

// Kernel register block for the q9scf_k_* adapters: D0, D1, A0, A1, A2
#define K_D0            0
#define K_D1            1
#define K_A0            2
#define K_A1            3
#define K_A2            4

struct scf_ctx {
    u32 pd;         // path descriptor
    u32 proc;       // process descriptor
    u32 regs;       // register frame of the caller
    u32 glob;       // system globals
};

// q9scf_68k_entry.a: driver call and kernel services. No "extern": that would select another
// calling convention that needs a non-re-entrant scratch area.
long q9scf_drvcall(u32 routine, u32 pd, u32 stat, long arg,
                   u32 proc, u32 regs, u32 glob);
long q9scf_k_prsnam(u32 *r);
long q9scf_k_gprocp(u32 *r);
long q9scf_k_attach(u32 *r);
long q9scf_k_detach(u32 *r);
long q9scf_k_srqmem(u32 *r);
long q9scf_k_srtmem(u32 *r);
long q9scf_k_ioqu(u32 *r);

//-------------------------------------------------------------------------------------------------
// Function:     drv
// Description:  Call one entry of the driver of a device.
// Parameter:    struct scf_ctx *c                call context
//               u32 dev                          device table entry
//               int slot                         D_READ, D_WRITE, D_GETSTAT or D_SETSTAT
//               long arg                         character (write) or status code
// Return:       long                             >= 0 on success (read: the character), < 0 on
//                                                error with the error code in the low 16 bits.
//-------------------------------------------------------------------------------------------------
static long drv(struct scf_ctx *c, u32 dev, int slot, long arg)
{
    u32 mod;
    u32 stat;
    u32 tab;

    stat = L(dev + V_STAT);
    mod = L(dev + V_DRIV);
    tab = mod + L(mod + M_EXEC);
    W(stat + V_WAKE) = 0;
    return q9scf_drvcall(mod + W(tab + slot), c->pd, stat, arg,
                       c->proc, c->regs, c->glob);
}

//-------------------------------------------------------------------------------------------------
// Function:     errcode
// Description:  Turn a negative driver result into a positive error code.
// Parameter:    long r                           driver result (< 0)
// Return:       long                             error code 1..65535.
//-------------------------------------------------------------------------------------------------
static long errcode(long r)
{
    return r & 0xffff;
}

//-------------------------------------------------------------------------------------------------
// Function:     load_chars
// Description:  Copy the control characters of the path into the driver static storage, where the
//               driver's interrupt side reads them.
// Parameter:    u32 pd                           path descriptor
//               u32 stat                         driver static storage
// Return:       -
//-------------------------------------------------------------------------------------------------
static void load_chars(u32 pd, u32 stat)
{
    B(stat + V_PCHR) = B(pd + PD_PSC);
    B(stat + V_INTR) = B(pd + PD_INT);
    B(stat + V_QUIT) = B(pd + PD_QUT);
    B(stat + V_XON) = B(pd + PD_XON);
    B(stat + V_XOFF) = B(pd + PD_XOFF);
    if (B(pd + PD_PAR) != 0) {
        B(stat + V_TYPE) = B(pd + PD_PAR);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     release
// Description:  Give up the devices of the path if this process holds them.
// Parameter:    struct scf_ctx *c                call context
// Return:       -
//-------------------------------------------------------------------------------------------------
static void release(struct scf_ctx *c)
{
    u32 pid;
    u32 dev;
    u32 stat;

    pid = W(c->pd + PD_CPR);
    dev = L(c->pd + PD_DEV);
    stat = L(dev + V_STAT);
    if (W(stat + V_BUSY) == pid) {
        W(stat + V_BUSY) = 0;
    }
    dev = L(c->pd + PD_DV2);
    if (dev != 0) {
        stat = L(dev + V_STAT);
        if (W(stat + V_BUSY) == pid) {
            W(stat + V_BUSY) = 0;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     claim_dev
// Description:  Make this process the user of one device, waiting in the I/O queue of the current
//               user if necessary. Before waiting, all devices of the path are released, so the
//               caller must claim them again from the start.
// Parameter:    struct scf_ctx *c                call context
//               u32 dev                          device table entry
//               int *waited                      set to 1 if the process had to wait
// Return:       long                             0 on success, else the signal or error that ended
//                                                the wait.
//-------------------------------------------------------------------------------------------------
static long claim_dev(struct scf_ctx *c, u32 dev, int *waited)
{
    u32 stat;
    u32 pid;
    u32 owner;
    u32 sig;
    u32 r[5];

    stat = L(dev + V_STAT);
    pid = W(c->pd + PD_CPR);
    for (;;) {
        owner = W(stat + V_BUSY);
        if (owner == 0) {
            W(stat + V_BUSY) = (u16)pid;
            W(stat + V_LPRC) = (u16)pid;
            load_chars(c->pd, stat);
            return 0;
        }
        if (owner == pid) {
            return 0;
        }
        release(c);
        r[K_D0] = owner;
        q9scf_k_ioqu(r);
        *waited = 1;
        sig = W(c->proc + P_SIGNAL);
        if (sig != 0 && sig < SIG_DEADLY_END) {
            return (long)sig;
        }
        if ((B(c->proc + P_STATE) & STATE_CONDEMNED) != 0) {
            return SIG_ABORT;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     acquire
// Description:  Claim the device of the path and its echo device.
// Parameter:    struct scf_ctx *c                call context
// Return:       long                             0 on success, Q9_ERR_HANGUP if the line dropped,
//                                                else the signal or error that ended a wait.
//-------------------------------------------------------------------------------------------------
static long acquire(struct scf_ctx *c)
{
    u32 dev;
    u32 dv2;
    u32 stat;
    u32 p;
    int waited;
    long e;

    dev = L(c->pd + PD_DEV);
    stat = L(dev + V_STAT);
    if (B(stat + V_HANGUP) != 0) {
        B(stat + V_HANGUP) = 0;
        p = L(stat + V_PATHS);
        while (p != 0) {
            B(p + PD_LOST) = 1;
            p = L(p + PD_PATHS);
        }
    }
    if (B(c->pd + PD_LOST) != 0) {
        return Q9_ERR_HANGUP;
    }
    dv2 = L(c->pd + PD_DV2);
    for (;;) {
        waited = 0;
        e = claim_dev(c, dev, &waited);
        if (e != 0) {
            return e;
        }
        if (dv2 != 0) {
            e = claim_dev(c, dv2, &waited);
            if (e != 0) {
                return e;
            }
        }
        if (waited == 0) {
            return 0;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     getch
// Description:  Read one character from the device; blocks in the driver. Any input restarts the
//               page pause line count.
// Parameter:    struct scf_ctx *c                call context
// Return:       long                             character 0..255, or < 0 with the error code in
//                                                the low word.
//-------------------------------------------------------------------------------------------------
static long getch(struct scf_ctx *c)
{
    u32 dev;
    u32 dv2;

    dev = L(c->pd + PD_DEV);
    dv2 = L(c->pd + PD_DV2);
    if (dv2 == 0) {
        dv2 = dev;
    }
    B(L(dv2 + V_STAT) + V_LINE) = B(c->pd + PD_PAG);
    return drv(c, dev, D_READ, 0);
}

//-------------------------------------------------------------------------------------------------
// Function:     putraw
// Description:  Send one character to the echo device, unchanged.
// Parameter:    struct scf_ctx *c                call context
//               long ch                          character
// Return:       long                             0 on success (also if the path has no output
//                                                device), < 0 on error.
//-------------------------------------------------------------------------------------------------
static long putraw(struct scf_ctx *c, long ch)
{
    u32 dv2;
    long r;

    dv2 = L(c->pd + PD_DV2);
    if (dv2 == 0) {
        return 0;
    }
    r = drv(c, dv2, D_WRITE, ch);
    if (r < 0) {
        return r;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     waitkey
// Description:  Hold output until a key other than the pause character arrives.
// Parameter:    struct scf_ctx *c                call context
// Return:       -
//-------------------------------------------------------------------------------------------------
static void waitkey(struct scf_ctx *c)
{
    long r;
    long psc;

    psc = B(c->pd + PD_PSC);
    for (;;) {
        r = getch(c);
        if (r < 0) {
            return;
        }
        if (r != psc) {
            return;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     outch
// Description:  Send one character with end-of-line handling. A carriage return honours a pending
//               pause and the page pause, resets the column and, in formatted mode, appends the
//               line feed and the configured nulls.
// Parameter:    struct scf_ctx *c                call context
//               long ch                          character
//               int echo                         1 = echo of input (no pause handling), 0 = program
//                                                output
// Return:       long                             0 on success, < 0 on error.
//-------------------------------------------------------------------------------------------------
static long outch(struct scf_ctx *c, long ch, int echo)
{
    u32 dv2;
    u32 stat;
    long r;
    long n;

    dv2 = L(c->pd + PD_DV2);
    if (dv2 == 0) {
        return 0;
    }
    if (ch != CHAR_CR) {
        W(c->pd + PD_COL) = (u16)(W(c->pd + PD_COL) + 1);
        return putraw(c, ch);
    }
    stat = L(dv2 + V_STAT);
    if (echo == 0) {
        if (B(stat + V_PAUS) != 0) {
            // consume input up to the pause character, then wait
            for (;;) {
                r = getch(c);
                if (r < 0) {
                    break;
                }
                if (r == B(c->pd + PD_PSC)) {
                    break;
                }
            }
            waitkey(c);
        } else if (B(c->pd + PD_PAU) != 0) {
            n = B(stat + V_LINE);
            n = (n - 1) & 0xff;
            B(stat + V_LINE) = (u8)n;
            if (n == 0) {
                waitkey(c);
            }
        }
    }
    B(stat + V_PAUS) = 0;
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
    while (n > 0) {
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
// Description:  Echo an input character if the path has echo enabled.
// Parameter:    struct scf_ctx *c                call context
//               long ch                          character; control characters other than CR show
//                                                as '.'
// Return:       -
//-------------------------------------------------------------------------------------------------
static void echoch(struct scf_ctx *c, long ch)
{
    if (B(c->pd + PD_EKO) == 0) {
        return;
    }
    if (ch < CHAR_SPACE && ch != CHAR_CR) {
        ch = '.';
    }
    outch(c, ch, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     erase
// Description:  Remove the last echoed character from the screen.
// Parameter:    struct scf_ctx *c                call context
// Return:       -
//-------------------------------------------------------------------------------------------------
static void erase(struct scf_ctx *c)
{
    long bse;

    if (B(c->pd + PD_EKO) == 0) {
        return;
    }
    bse = B(c->pd + PD_BSE);
    putraw(c, bse);
    if (B(c->pd + PD_BSO) != 0) {
        putraw(c, ' ');
        putraw(c, bse);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     upcase
// Description:  Fold a lower case letter to upper case if the path asks for it.
// Parameter:    u32 pd                           path descriptor
//               long ch                          character
// Return:       long                             the character, possibly folded.
//-------------------------------------------------------------------------------------------------
static long upcase(u32 pd, long ch)
{
    if (B(pd + PD_UPC) != 0 && ch >= 'a' && ch <= 'z') {
        return ch - CASE_DIFF;
    }
    return ch;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_read
// Description:  Q$Read: unedited input of up to R_D1 characters. Ends at the end-of-record
//               character. The end-of-file character as first input gives Q9_ERR_EOF.
// Parameter:    struct scf_ctx *c                call context
// Return:       long                             0 or error code; R_D1 = characters read.
//-------------------------------------------------------------------------------------------------
static long do_read(struct scf_ctx *c)
{
    u32 max;
    u32 done;
    u32 buf;
    long r;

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
        B(buf + done) = (u8)r;
        done = done + 1;
        L(c->regs + R_D1) = done;
        if (B(c->pd + PD_EKO) != 0) {
            outch(c, r, 1);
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
// Description:  Q$ReadLn: one edited input line of up to R_D1 characters. The line is edited in the
//               path buffer and handed to the caller at the end; that buffer also holds the
//               previous line for the repeat character.
// Parameter:    struct scf_ctx *c                call context
// Return:       long                             0 or error code; R_D1 = characters returned,
//                                                including the end-of-record character.
//-------------------------------------------------------------------------------------------------
static long do_readln(struct scf_ctx *c)
{
    u32 pd;
    u32 max;
    u32 n;
    u32 i;
    u32 buf;
    u32 dst;
    u32 prev;
    long r;
    long ch;

    pd = c->pd;
    B(pd + PD_RAWF) = 0;
    max = L(c->regs + R_D1);
    if (max == 0) {
        return 0;
    }
    if (max > LINE_MAX) {
        max = LINE_MAX;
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
        ch = r;
        if (ch != 0) {
            if (ch == B(pd + PD_EOR)) {
                B(buf + n) = (u8)ch;
                echoch(c, CHAR_CR);
                W(pd + PD_MAX) = (u16)n;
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
            } else if (ch == B(pd + PD_DEL)) {
                if (B(pd + PD_DLO) != 0) {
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
            } else if (ch == B(pd + PD_PSC) || ch == B(pd + PD_INT) ||
                       ch == B(pd + PD_QUT)) {
                continue;       // acted on by the driver, not data
            }
        }
        if (n + 1 >= max) {
            if (B(pd + PD_OVF) != 0 && B(pd + PD_EKO) != 0) {
                putraw(c, B(pd + PD_OVF));
            }
            continue;
        }
        ch = upcase(pd, ch);
        B(buf + n) = (u8)ch;
        n = n + 1;
        echoch(c, ch);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     do_write
// Description:  Q$Write and Q$WritLn: output of up to R_D1 characters.
// Parameter:    struct scf_ctx *c                call context
//               int fmt                          1 = WritLn (case folding, tabs, stop at end of
//                                                record), 0 = Write (unchanged)
// Return:       long                             0 or error code; R_D1 = characters used from the
//                                                caller.
//-------------------------------------------------------------------------------------------------
static long do_write(struct scf_ctx *c, int fmt)
{
    u32 pd;
    u32 max;
    u32 done;
    u32 src;
    u32 tabs;
    u32 col;
    u32 k;
    long ch;
    long out;
    long r;
    u32 dv2;
    u32 stat;
    u32 mod;
    u32 wr;
    u32 eor;
    u32 tab;
    u32 upc;

    pd = c->pd;
    if (fmt != 0) {
        B(pd + PD_RAWF) = 0;
    } else {
        B(pd + PD_RAWF) = 1;
    }
    max = L(c->regs + R_D1);
    src = L(c->regs + R_A0);
    done = 0;
    dv2 = L(pd + PD_DV2);
    if (dv2 == 0) {
        L(c->regs + R_D1) = max;        // no output device: discard
        return 0;
    }
    stat = L(dv2 + V_STAT);
    mod = L(dv2 + V_DRIV);
    wr = mod + W(mod + L(mod + M_EXEC) + D_WRITE);
    eor = B(pd + PD_EOR);
    tab = B(pd + PD_TAB);
    upc = B(pd + PD_UPC);
    while (done < max) {
        ch = B(src + done);
        done = done + 1;
        out = ch;
        // fast path: a plain printable character, straight to the driver
        if (ch >= CHAR_SPACE && ch != tab && ch != eor && (upc == 0 || ch < 'a' || ch > 'z')) {
            W(pd + PD_COL) = (u16)(W(pd + PD_COL) + 1);
            W(stat + V_WAKE) = 0;
            r = q9scf_drvcall(wr, pd, stat, ch, c->proc, c->regs, c->glob);
            if (r < 0) {
                L(c->regs + R_D1) = done;
                return errcode(r);
            }
            continue;
        }
        if (ch != 0 && fmt != 0) {
            out = upcase(pd, ch);
            if (out == B(pd + PD_TAB)) {
                tabs = B(pd + PD_TABS);
                k = 1;
                if (tabs != 0) {
                    col = W(pd + PD_COL);
                    while (col >= tabs) {
                        col = col - tabs;
                    }
                    k = tabs - col;
                }
                while (k != 0) {
                    r = outch(c, ' ', 0);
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
// Function:     close_parts
// Description:  Detach the echo device and free the line buffer of a path.
// Parameter:    struct scf_ctx *c                call context
// Return:       -
//-------------------------------------------------------------------------------------------------
static void close_parts(struct scf_ctx *c)
{
    u32 r[5];

    if (L(c->pd + PD_DV2) != 0) {
        r[K_A2] = L(c->pd + PD_DV2);
        q9scf_k_detach(r);
        L(c->pd + PD_DV2) = 0;
    }
    if (L(c->pd + PD_BUF) != 0) {
        r[K_D0] = LINE_MAX;
        r[K_A2] = L(c->pd + PD_BUF);
        q9scf_k_srtmem(r);
        L(c->pd + PD_BUF) = 0;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     do_open
// Description:  Q$Open and Q$Create: set up a path to a character device. The pathname must be a
//               device name only. Output goes to the echo device named by the descriptor, which is
//               attached here.
// Parameter:    struct scf_ctx *c                call context (R_A0 = pathname)
// Return:       long                             0 or error code; R_A0 = behind the device name.
//-------------------------------------------------------------------------------------------------
static long do_open(struct scf_ctx *c)
{
    u32 pd;
    u32 dev;
    u32 stat;
    u32 dv2;
    u32 nxt;
    u32 d2p;
    u32 delim;
    u32 end;
    u32 r[5];
    long e;

    pd = c->pd;
    L(pd + PD_DV2) = 0;
    L(pd + PD_BUF) = 0;
    B(pd + PD_LOST) = 0;
    if ((B(pd + PD_MOD) & MODE_DIR) != 0) {
        return Q9_ERR_BMODE;
    }
    r[K_A0] = L(c->regs + R_A0);
    e = q9scf_k_prsnam(r);
    if (e != 0) {
        return e;
    }
    delim = r[K_D0] & 0xff;
    end = r[K_A1];
    if (delim != 0 && delim != CHAR_CR && delim != CHAR_SPACE) {
        return Q9_ERR_BPNAM;
    }
    r[K_D0] = LINE_MAX;
    e = q9scf_k_srqmem(r);
    if (e != 0) {
        return e;
    }
    L(pd + PD_BUF) = r[K_A2];
    B(r[K_A2]) = CHAR_CR;
    W(pd + PD_MAX) = 0;

    dev = L(pd + PD_DEV);
    L(pd + PD_TBL) = dev;               // option section: device table entry
    d2p = W(pd + PD_D2P);
    if (d2p != 0) {
        r[K_D0] = B(pd + PD_MOD) & MODE_RW;
        r[K_A0] = L(dev + V_DESC) + d2p;
        e = q9scf_k_attach(r);
        if (e != 0) {
            close_parts(c);
            return e;
        }
        L(pd + PD_DV2) = r[K_A2];
    }
    nxt = L(pd + PD_PATHS);
    if (nxt != 0) {
        W(pd + PD_PAR) = W(nxt + PD_PAR);   // line settings in effect
    }
    e = drv(c, dev, D_SETSTAT, SS_OPEN);
    if (e < 0 && errcode(e) != Q9_ERR_UNKSVC) {
        close_parts(c);
        return errcode(e);
    }
    stat = L(dev + V_STAT);
    B(stat + V_LINE) = B(pd + PD_PAG);
    dv2 = L(pd + PD_DV2);
    if (dv2 != 0) {
        L(stat + V_DEV2) = L(dv2 + V_STAT);
        B(stat + V_PCHR) = B(pd + PD_PSC);
    }
    if (W(stat + V_LPRC) == 0) {
        W(stat + V_LPRC) = W(c->proc + P_ID);
    }
    L(c->regs + R_A0) = end;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     has_path
// Description:  Tell whether a process still refers to a system path.
// Parameter:    u32 proc                         process descriptor
//               u32 pdnum                        system path number
// Return:       int                              1 if one of its 32 path slots holds the number,
//                                                else 0.
//-------------------------------------------------------------------------------------------------
static int has_path(u32 proc, u32 pdnum)
{
    u32 i;

    for (i = 0; i < P_PATH_BYTES; i = i + 2) {
        if ((W(proc + P_PATH + i) & 0x7fff) == pdnum) {
            return 1;
        }
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     pass_lprc
// Description:  On close, hand "last process" of a device to the parent if the closing process held
//               it. Keyboard signals go to that process, so it must not keep pointing at a process
//               that gave the path up.
// Parameter:    struct scf_ctx *c                call context
//               u32 dev                          device table entry, may be 0
// Return:       -
//-------------------------------------------------------------------------------------------------
static void pass_lprc(struct scf_ctx *c, u32 dev)
{
    u32 stat;
    u32 parent;
    u32 next;
    u32 r[5];

    if (dev == 0) {
        return;
    }
    stat = L(dev + V_STAT);
    if (W(stat + V_LPRC) != W(c->pd + PD_CPR)) {
        return;
    }
    next = 0;
    if (W(c->pd + PD_COUNT) != 0) {
        parent = W(c->proc + P_PID);
        r[K_D0] = parent;
        if (q9scf_k_gprocp(r) == 0) {
            if (has_path(r[K_A1], W(c->pd + PD_PD)) != 0) {
                next = parent;
            }
        }
    }
    W(stat + V_LPRC) = (u16)next;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_close
// Description:  Q$Close: called on every close of the path. The driver is told when a process lets
//               go of the path and when the last user is gone; only then the resources are freed.
// Parameter:    struct scf_ctx *c                call context
// Return:       long                             0.
//-------------------------------------------------------------------------------------------------
static long do_close(struct scf_ctx *c)
{
    u32 dev;

    dev = L(c->pd + PD_DEV);
    if (has_path(c->proc, W(c->pd + PD_PD)) == 0) {
        drv(c, dev, D_SETSTAT, SS_RELEA);
        pass_lprc(c, dev);
        pass_lprc(c, L(c->pd + PD_DV2));
    }
    if (W(c->pd + PD_COUNT) == 0) {
        drv(c, dev, D_SETSTAT, SS_CLOSE);
        close_parts(c);
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_getstat
// Description:  Q$GetStt: status codes are answered by the driver. The path options (code 0) were
//               already filled in by the I/O manager; a driver that does not know the code is
//               not an error there.
// Parameter:    struct scf_ctx *c                call context (R_D1 = code)
// Return:       long                             0 or error code.
//-------------------------------------------------------------------------------------------------
static long do_getstat(struct scf_ctx *c)
{
    u32 code;
    long r;

    code = W(c->regs + R_D1 + R_LOW_WORD);
    r = drv(c, L(c->pd + PD_DEV), D_GETSTAT, (long)code);
    if (r < 0) {
        if (code == SS_OPT && errcode(r) == Q9_ERR_UNKSVC) {
            return 0;
        }
        return errcode(r);
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_setstat
// Description:  Q$SetStt: code 0 replaces the path options, everything else goes to the driver. A
//               changed parity/baud word applies to every path of the device.
// Parameter:    struct scf_ctx *c                call context (R_D1 = code, R_A0 = option buffer
//                                                for code 0)
// Return:       long                             0 or error code.
//-------------------------------------------------------------------------------------------------
static long do_setstat(struct scf_ctx *c)
{
    u32 pd;
    u32 dev;
    u32 stat;
    u32 code;
    u32 user;
    u32 p;
    u32 i;
    long r;

    pd = c->pd;
    dev = L(pd + PD_DEV);
    code = W(c->regs + R_D1 + R_LOW_WORD);
    if (code != SS_OPT) {
        r = drv(c, dev, D_SETSTAT, (long)code);
        if (r < 0) {
            return errcode(r);
        }
        return 0;
    }
    stat = L(dev + V_STAT);
    user = L(c->regs + R_A0);
    if (W(user + PD_PAR - PD_OPT) != W(pd + PD_PAR)) {
        p = L(stat + V_PATHS);
        while (p != 0) {
            W(p + PD_PAR) = W(user + PD_PAR - PD_OPT);
            p = L(p + PD_PATHS);
        }
    }
    for (i = 0; i < OPT_COPY; i = i + 1) {
        B(pd + PD_OPT + i) = B(user + i);
    }
    r = drv(c, dev, D_SETSTAT, SS_OPT);
    if (r < 0 && errcode(r) != Q9_ERR_UNKSVC) {
        return errcode(r);
    }
    load_chars(pd, stat);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9scf_dispatch
// Description:  File manager entry, called from q9scf_68k_entry.a. Transfers and SetStat run with
//               the devices claimed, so output of two processes does not interleave within a call.
// Parameter:    long op                          entry number OP_CREATE .. OP_CLOSE
//               u32 pd                           path descriptor
//               u32 proc                         process descriptor of the caller
//               u32 regs                         caller register frame
//               u32 glob                         system globals
// Return:       long                             0 on success, else the error code for the caller.
//-------------------------------------------------------------------------------------------------
long q9scf_dispatch(long op, u32 pd, u32 proc, u32 regs, u32 glob)
{
    struct scf_ctx ctx;
    long e;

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
    if (op == OP_SEEK) {
        return 0;
    }
    if (op == OP_MAKDIR || op == OP_CHGDIR) {
        return Q9_ERR_BPNAM;
    }
    if (op == OP_DELETE) {
        return Q9_ERR_BMODE;
    }
    if (op < OP_READ || op > OP_SETSTAT) {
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
    } else if (op == OP_WRITLN) {
        e = do_write(&ctx, 1);
    } else {
        e = do_setstat(&ctx);
    }
    release(&ctx);
    return e;
}
