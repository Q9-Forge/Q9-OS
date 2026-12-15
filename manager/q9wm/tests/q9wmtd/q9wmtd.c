//-------------------------------------------------------------------------------------------------
// File:         q9wmtd.c
//
// Description:  Test driver for the window file manager q9wm (module q9wmtd): bitmaps in RAM
//               without a display. It keeps the bitmap table, serves Read from the input buffer
//               of a path's target, logs what Write sends per target and gives the log back
//               with a test status code. Entered through q9wmtd_68k_entry.a as q9wmtd_entry().
//               Layout of the static storage: docs/spec.md, 6.2 - 6.6.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-15| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdint.h>

#define B(a) *(uint8_t *)(a)
#define W(a) *(uint16_t *)(a)
#define L(a) *(uint32_t *)(a)

// Error codes
#define ERR_UNKSVC          0x00D0      // unknown status code
#define ERR_NOTRDY          0x00F6      // no input
#define ERR_NO_BITMAP       0x4004      // no free entry in the bitmap table

// Register frame of the caller
#define R_D1                4
#define R_D2                8
#define R_A0                32
#define R_LOW_WORD          2

// Process descriptor
#define P_ID                0
#define P_SIGNAL            0x26

// Path descriptor: bitmap block of the path (spec 6.1)
#define PD_BM               0x46

// Terminal part (spec 6.2)
#define T_WAKE              0x08
#define T_INCNT             0x54
#define T_INOUT             0x56
#define T_INNXT             0x5A
#define T_INBUF             0x5E
#define T_INSIZE            256
#define T_SIGPRC            0x15E
#define T_SIGCOD            0x160
#define T_PART_END          0x176       // end of the terminal part

// Device static storage (spec 6.3, 6.4)
#define G_KBDPATH           0x1CE
#define G_FOCUS             0x20E
#define G_IRQSR             0x282
#define G_BMTAB             0x38E
#define G_NBITMAP           32
#define G_FIXED_END         0x40E       // end of the bitmap table
#define G_AUX_START         0x7F4C      // first auxiliary field
#define G_AXOUT             0x7F50
#define G_AXIN              0x7F54
#define G_AXEND             0x7F58
#define G_AXBUF             0x7F5C
#define G_AXBUF_END         0x7F9C
#define G_AXPUT             0x7FA4
#define G_AUX_END           0x7FA8
#define G_LOG               0x4000      // output log of the console target (test only)
#define IRQ_MASK_SR         0x2700      // SR: supervisor, all interrupts masked

// Bitmap block (spec 6.5)
#define BLOCK_SIZE          0x400       // size of a bitmap block of this driver
#define B_DESC              0x19C
#define BD_ID               0x00
#define BD_COLS             0x06
#define BD_ROWS             0x08
#define BD_BPP              0x0A
#define BD_NAME             0x74
#define BD_NAME_MAX         31          // characters of the name field
#define B_LOG               0x240       // output log of the bitmap (test only)

// Output log: count word, then the characters
#define LOG_COUNT           0
#define LOG_DATA            2
#define LOG_MAX             0x1BE       // characters per log

// Parameter block of QSS_CrBm (spec 6.6)
#define CRBM_COLS           0
#define CRBM_ROWS           2
#define CRBM_BPP            4
#define CRBM_NAME           6

// Status codes
#define SS_OPT              0x00
#define SS_READY            0x01
#define SS_SSIG             0x1A
#define SS_RELEA            0x1B
#define SS_OPEN             0x2A
#define SS_CLOSE            0x2B
#define SS_CRBM             0x100
#define SS_TWND             0x104       // touch window: the path's bitmap gets the focus
#define SS_TDLOG            0x2F0       // test: copy and clear the output log of the target

// Entry numbers (q9wmtd_68k_entry.a)
#define OP_INIT             0
#define OP_READ             1
#define OP_WRITE            2
#define OP_GETSTAT          3
#define OP_SETSTAT          4
#define OP_TERM             5

// Kernel register block of the wmtd_k_* adapters: D0, D1, A2
#define K_D0                0
#define K_D1                1
#define K_A2                2
#define K_REGS              3

// q9wmtd_68k_entry.a
int32_t wmtd_k_sleep(uint32_t *r);
int32_t wmtd_k_send(uint32_t *r);
int32_t wmtd_k_srqmem(uint32_t *r);

//-------------------------------------------------------------------------------------------------
// Function:     clear
// Description:  Clear a memory range.
// Parameter:    uint32_t from                    first byte
//               uint32_t to                      end (exclusive)
// Return:       -
//-------------------------------------------------------------------------------------------------
static void clear(uint32_t from, uint32_t to)
{
    while (from < to) {
        B(from) = 0;
        from = from + 1;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     term_init
// Description:  Initialise the terminal part of a target: empty input buffer.
// Parameter:    uint32_t t                       target
// Return:       -
//-------------------------------------------------------------------------------------------------
static void term_init(uint32_t t)
{
    clear(t, T_PART_END + t);
    L(t + T_INOUT) = t + T_INBUF;
    L(t + T_INNXT) = t + T_INBUF;
}

//-------------------------------------------------------------------------------------------------
// Function:     target
// Description:  Target of a path: its bitmap block, else the device static storage.
// Parameter:    uint32_t pd                      path descriptor
//               uint32_t stat                    device static storage
// Return:       uint32_t                         target
//-------------------------------------------------------------------------------------------------
static uint32_t target(uint32_t pd, uint32_t stat)
{
    if (L(pd + PD_BM) != 0) {
        return L(pd + PD_BM);
    }
    return stat;
}

//-------------------------------------------------------------------------------------------------
// Function:     log_of
// Description:  Output log of a target.
// Parameter:    uint32_t t                       target
//               uint32_t stat                    device static storage
// Return:       uint32_t                         address of the log
//-------------------------------------------------------------------------------------------------
static uint32_t log_of(uint32_t t, uint32_t stat)
{
    if (t == stat) {
        return stat + G_LOG;
    }
    return t + B_LOG;
}

//-------------------------------------------------------------------------------------------------
// Function:     send
// Description:  Send a signal to a process.
// Parameter:    uint32_t pid                     process id
//               uint32_t sig                     signal code
// Return:       -
//-------------------------------------------------------------------------------------------------
static void send(uint32_t pid, uint32_t sig)
{
    uint32_t r[K_REGS];

    r[K_D0] = pid;
    r[K_D1] = sig;
    wmtd_k_send(r);
}

//-------------------------------------------------------------------------------------------------
// Function:     do_init
// Description:  Initialise the device static storage (spec 6.3).
// Parameter:    uint32_t stat                    device static storage
// Return:       int32_t                          0
//-------------------------------------------------------------------------------------------------
static int32_t do_init(uint32_t stat)
{
    clear(stat, stat + G_FIXED_END);
    term_init(stat);
    W(stat + G_KBDPATH) = 0xFFFF;
    W(stat + G_IRQSR) = IRQ_MASK_SR;
    clear(stat + G_LOG, stat + G_LOG + LOG_DATA + LOG_MAX);
    clear(stat + G_AUX_START, stat + G_AUX_END);
    L(stat + G_AXOUT) = stat + G_AXBUF;
    L(stat + G_AXIN) = stat + G_AXBUF;
    L(stat + G_AXEND) = stat + G_AXBUF_END;
    W(stat + G_AXPUT) = 0xFFFF;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_read
// Description:  Read one character from the input buffer of the target; sleep while it is empty.
// Parameter:    uint32_t pd                      path descriptor
//               uint32_t stat                    device static storage
//               uint32_t proc                    process descriptor of the caller
// Return:       int32_t                          character, or -(signal)
//-------------------------------------------------------------------------------------------------
static int32_t do_read(uint32_t pd, uint32_t stat, uint32_t proc)
{
    uint32_t t;
    uint32_t p;
    uint32_t ch;
    uint32_t sig;
    uint32_t r[K_REGS];

    t = target(pd, stat);
    while (W(t + T_INCNT) == 0) {
        W(t + T_WAKE) = W(proc + P_ID);
        r[K_D0] = 0;
        wmtd_k_sleep(r);
        W(t + T_WAKE) = 0;
        sig = W(proc + P_SIGNAL);
        if (sig != 0) {
            return -(int32_t)sig;
        }
    }
    p = L(t + T_INOUT);
    ch = B(p);
    p = p + 1;
    if (p >= t + T_INBUF + T_INSIZE) {
        p = t + T_INBUF;
    }
    L(t + T_INOUT) = p;
    W(t + T_INCNT) = (uint16_t)(W(t + T_INCNT) - 1);
    return (int32_t)ch;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_write
// Description:  Append one character to the output log of the target (dropped when full).
// Parameter:    uint32_t pd                      path descriptor
//               uint32_t stat                    device static storage
//               uint32_t ch                      character
// Return:       int32_t                          0
//-------------------------------------------------------------------------------------------------
static int32_t do_write(uint32_t pd, uint32_t stat, uint32_t ch)
{
    uint32_t lg;
    uint32_t n;

    lg = log_of(target(pd, stat), stat);
    n = W(lg + LOG_COUNT);
    if (n < LOG_MAX) {
        B(lg + LOG_DATA + n) = (uint8_t)ch;
        W(lg + LOG_COUNT) = (uint16_t)(n + 1);
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     crbm
// Description:  QSS_CrBm: allocate a bitmap block, fill its descriptor from the parameter block,
//               enter it into the bitmap table and give it the focus.
// Parameter:    uint32_t stat                    device static storage
//               uint32_t regs                    register frame (cA0 = parameter block; on
//                                                return the bitmap block)
// Return:       int32_t                          0 or -(error)
//-------------------------------------------------------------------------------------------------
static int32_t crbm(uint32_t stat, uint32_t regs)
{
    uint32_t par;
    uint32_t name;
    uint32_t bm;
    uint32_t ix;
    uint32_t i;
    uint32_t r[K_REGS];
    int32_t e;

    for (ix = 0; ix < G_NBITMAP; ix = ix + 1) {
        if (L(stat + G_BMTAB + (ix << 2)) == 0) {
            break;
        }
    }
    if (ix >= G_NBITMAP) {
        return -ERR_NO_BITMAP;
    }
    r[K_D0] = BLOCK_SIZE;
    e = wmtd_k_srqmem(r);
    if (e != 0) {
        return -e;
    }
    bm = r[K_A2];
    clear(bm, bm + BLOCK_SIZE);
    term_init(bm);
    par = L(regs + R_A0);
    W(bm + B_DESC + BD_ID) = (uint16_t)(ix + 1);
    W(bm + B_DESC + BD_COLS) = W(par + CRBM_COLS);
    W(bm + B_DESC + BD_ROWS) = W(par + CRBM_ROWS);
    W(bm + B_DESC + BD_BPP) = W(par + CRBM_BPP);
    name = L(par + CRBM_NAME);
    for (i = 0; i < BD_NAME_MAX && B(name + i) != 0; i = i + 1) {
        B(bm + B_DESC + BD_NAME + i) = B(name + i);
    }
    L(stat + G_BMTAB + (ix << 2)) = bm;
    L(stat + G_FOCUS) = bm;
    L(regs + R_A0) = bm;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     tdlog
// Description:  Test code: copy at most cD2 characters of the target's output log to cA0, return
//               the count in cD1 and clear the log.
// Parameter:    uint32_t pd                      path descriptor
//               uint32_t stat                    device static storage
//               uint32_t regs                    register frame
// Return:       int32_t                          0
//-------------------------------------------------------------------------------------------------
static int32_t tdlog(uint32_t pd, uint32_t stat, uint32_t regs)
{
    uint32_t lg;
    uint32_t n;
    uint32_t i;
    uint32_t dst;

    lg = log_of(target(pd, stat), stat);
    n = W(lg + LOG_COUNT);
    if (n > L(regs + R_D2)) {
        n = L(regs + R_D2);
    }
    dst = L(regs + R_A0);
    for (i = 0; i < n; i = i + 1) {
        B(dst + i) = B(lg + LOG_DATA + i);
    }
    W(lg + LOG_COUNT) = 0;
    L(regs + R_D1) = n;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9wmtd_entry
// Description:  Driver entry, called from q9wmtd_68k_entry.a.
// Parameter:    int32_t op                       entry number OP_INIT .. OP_TERM
//               uint32_t pd                      path descriptor (Init: device descriptor)
//               uint32_t stat                    device static storage
//               uint32_t d0                      character or status code
//               uint32_t proc                    process descriptor of the caller
//               uint32_t regs                    register frame of the caller
//               uint32_t glob                    system globals
// Return:       int32_t                          result (Read: the character), < 0 = -(error)
//-------------------------------------------------------------------------------------------------
int32_t q9wmtd_entry(int32_t op, uint32_t pd, uint32_t stat, uint32_t d0, uint32_t proc,
                     uint32_t regs, uint32_t glob)
{
    uint32_t code;
    uint32_t t;
    uint32_t pid;

    if (op == OP_INIT) {
        return do_init(stat);
    }
    if (op == OP_TERM) {
        return 0;
    }
    if (op == OP_READ) {
        return do_read(pd, stat, proc);
    }
    if (op == OP_WRITE) {
        return do_write(pd, stat, d0 & 0xFF);
    }
    code = d0 & 0xFFFF;
    t = target(pd, stat);
    pid = W(proc + P_ID);
    if (op == OP_GETSTAT) {
        if (code == SS_READY) {
            if (W(t + T_INCNT) == 0) {
                return -ERR_NOTRDY;
            }
            L(regs + R_D1) = W(t + T_INCNT);
            return 0;
        }
        if (code == SS_TDLOG) {
            return tdlog(pd, stat, regs);
        }
        if (code == SS_OPT) {
            return 0;
        }
        return -ERR_UNKSVC;
    }
    if (code == SS_CRBM) {
        return crbm(stat, regs);
    }
    if (code == SS_TWND) {
        if (L(pd + PD_BM) != 0) {
            L(stat + G_FOCUS) = L(pd + PD_BM);
        }
        return 0;
    }
    if (code == SS_SSIG) {
        if (W(t + T_INCNT) != 0) {
            send(pid, W(regs + R_D2 + R_LOW_WORD));
        } else {
            W(t + T_SIGPRC) = (uint16_t)pid;
            W(t + T_SIGCOD) = W(regs + R_D2 + R_LOW_WORD);
        }
        return 0;
    }
    if (code == SS_RELEA) {
        if (W(t + T_SIGPRC) == pid) {
            W(t + T_SIGPRC) = 0;
        }
        return 0;
    }
    if (code == SS_OPT || code == SS_OPEN || code == SS_CLOSE) {
        return 0;
    }
    return -ERR_UNKSVC;
}
