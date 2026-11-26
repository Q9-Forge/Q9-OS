//-------------------------------------------------------------------------------------------------
// File:         q9pipe.c
//
// Description:  Pipe file manager of the Q9-System (module pipeman): an in-memory FIFO between
//               processes, anonymous ("/pipe") or named ("/pipe/name"). Entered through
//               q9pipe_68k_entry.a as q9pipe_dispatch().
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
//   - The pipe state lives in one allocated block (pipe block) that every path of the pipe
//     points to (PD_PIPE). Named pipes therefore work across separately opened paths; Q$Dup
//     shares the path descriptor itself.
//   - "No writer left" and "no reader left" follow from the sum of the use counts (PD_COUNT) of
//     all paths of the pipe minus the processes blocked on the other side.
//   - Waiting: one sleeping reader and one sleeping writer are woken by signal; further waiters
//     poll with a short sleep.
//   - A read returns as soon as some data was transferred (for ReadLn at the end of a line); a
//     write blocks until everything is in the pipe.

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;

// Memory access. QCC reads "B(name) & x" with a bare variable name as a cast of "&x"; write
// "x & B(name)" instead.
#define B(a) *(u8 *)(a)
#define W(a) *(u16 *)(a)
#define L(a) *(u32 *)(a)

// Q9 error numbers
#define Q9_ERR_BMODE    203         // bad mode (directory, or path without pipe)
#define Q9_ERR_UNKSVC   208         // unknown service or status code
#define Q9_ERR_EOF      211         // end of file: empty and no writer left
#define Q9_ERR_BPNAM    215         // bad path name
#define Q9_ERR_WRITE    245         // write error: full and no reader left
#define Q9_ERR_NOTRDY   246         // no data ready

// Register frame of the caller
#define R_D0            0
#define R_D1            4
#define R_D2            8
#define R_A0            32
#define R_LOW_WORD      2           // low word of a long register

// Process descriptor
#define P_ID            0           // process ID
#define P_SIGNAL        38          // pending signal
#define P_IOQN          726         // next process in the I/O queue

// Device table entry, driver static storage, path descriptor
#define V_STAT          4           // device table: static storage
#define V_PATHS         10          // static storage: first path of the device
#define PD_MODE         2           // path descriptor: access mode
#define PD_DEV          4           // device table entry
#define PD_CPR          8           // process that currently uses the path
#define PD_PATHS        22          // next path of the device
#define PD_COUNT        26          // use count
#define PD_PIPE         42          // pipe block shared by all paths of the pipe

#define MODE_DIR        0x80        // PD_MODE: directory access

// Pipe block
#define PB_SIZE         0           // data bytes
#define PB_HEAD         4           // next byte to read
#define PB_TAIL         8           // next byte to write
#define PB_COUNT        12          // bytes in the pipe
#define PB_RWAIT        16          // word: readers blocked
#define PB_WWAIT        18          // word: writers blocked
#define PB_RPID         20          // word: reader to wake
#define PB_WPID         22          // word: writer to wake
#define PB_SPID         24          // word: process to signal on data (SS_SSIG)
#define PB_SSIG         26          // word: that signal
#define PB_NAME         28          // name, 29 bytes, empty for an anonymous pipe
#define PB_DATA         64          // start of the data ring
#define PIPE_DATA       1024        // size of the data ring
#define PIPE_BLOCK      (PB_DATA + PIPE_DATA)
#define PIPE_NAME_MAX   28          // longest pipe name (PB_NAME holds the terminating zero)

// Status codes
#define SS_OPT          0           // path options
#define SS_READY        1           // bytes waiting
#define SS_SIZE         2           // size
#define SS_EOF          6           // end of file
#define SS_DEVNM        14          // device name
#define SS_SSIG         26          // send a signal when data arrives
#define SS_RELEA        27          // release SS_SSIG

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

// Kernel register block for the q9pipe_k_* adapters: D0, D1, A0, A1, A2
#define K_D0            0
#define K_D1            1
#define K_A0            2
#define K_A1            3
#define K_A2            4

#define SIG_WAKE        1           // wake-up signal
#define SIG_DEADLY_END  32          // signals below this number (except SIG_WAKE) end a wait
#define SLEEP_FOREVER   0           // Q$Sleep: until a signal arrives
#define SLEEP_RETRY     1           // Q$Sleep ticks while the path is taken
#define SLEEP_POLL      2           // Q$Sleep ticks for a waiter without a wake slot
#define CHAR_CR         13          // line end for ReadLn and WritLn
#define CASE_BIT        0x20        // ASCII bit that makes a letter lower case

struct pipe_ctx {
    u32 pd;
    u32 proc;
    u32 regs;
    u32 glob;
};

// q9pipe_68k_entry.a (no "extern": that would select another calling convention)
long q9pipe_k_prsnam(u32 *r);
long q9pipe_k_srqmem(u32 *r);
long q9pipe_k_srtmem(u32 *r);
long q9pipe_k_sleep(u32 *r);
long q9pipe_k_send(u32 *r);

//-------------------------------------------------------------------------------------------------
// Function:     first_path
// Description:  First path of the pipe device (list head in the driver static storage).
// Parameter:    u32 pd                           path descriptor
// Return:       u32                              first path descriptor of the device
//-------------------------------------------------------------------------------------------------
static u32 first_path(u32 pd)
{
    return L(L(L(pd + PD_DEV) + V_STAT) + V_PATHS);
}

//-------------------------------------------------------------------------------------------------
// Function:     users
// Description:  Sum of the use counts of all paths that share a pipe block.
// Parameter:    u32 pd                           path descriptor
//               u32 pb                           pipe block
// Return:       u32                              sum of PD_COUNT
//-------------------------------------------------------------------------------------------------
static u32 users(u32 pd, u32 pb)
{
    u32 p;
    u32 n;

    n = 0;
    for (p = first_path(pd); p != 0; p = L(p + PD_PATHS)) {
        if (L(p + PD_PIPE) == pb) {
            n = n + W(p + PD_COUNT);
        }
    }
    return n;
}

//-------------------------------------------------------------------------------------------------
// Function:     wake
// Description:  Sends the wake-up signal to the process recorded in a slot and clears the slot.
// Parameter:    u32 slot                         PB_RPID or PB_WPID of a pipe block
// Return:       -
//-------------------------------------------------------------------------------------------------
static void wake(u32 slot)
{
    u32 r[5];
    u32 pid;

    pid = W(slot);
    if (pid != 0) {
        W(slot) = 0;
        r[K_D0] = pid;
        r[K_D1] = SIG_WAKE;
        q9pipe_k_send(r);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     block
// Description:  Sleeps until the other side changes the pipe. A process that finds the slot
//               taken sleeps SLEEP_POLL ticks instead. The path is released while sleeping and
//               the I/O queue of the process is woken: reader and writer of an anonymous pipe
//               share one path descriptor, so the other side must get through the I/O manager.
// Parameter:    struct pipe_ctx *c               call context
//               u32 slot                         PB_RPID or PB_WPID of the pipe block
// Return:       long                             0, or the deadly signal that ended the sleep
//-------------------------------------------------------------------------------------------------
static long block(struct pipe_ctx *c, u32 slot)
{
    u32 r[5];
    u32 sig;
    u32 pid;
    u32 next;

    pid = W(c->proc + P_ID);
    W(c->pd + PD_CPR) = 0;
    next = W(c->proc + P_IOQN);
    if (next != 0) {
        W(c->proc + P_IOQN) = 0;
        r[K_D0] = next;
        r[K_D1] = SIG_WAKE;
        q9pipe_k_send(r);
    }
    if (W(slot) == 0 || W(slot) == pid) {
        W(slot) = (u16)pid;
        r[K_D0] = SLEEP_FOREVER;
    } else {
        r[K_D0] = SLEEP_POLL;
    }
    q9pipe_k_sleep(r);
    if (W(slot) == pid) {
        W(slot) = 0;
    }
    // take the path back
    while (W(c->pd + PD_CPR) != 0 && W(c->pd + PD_CPR) != pid) {
        r[K_D0] = SLEEP_RETRY;
        q9pipe_k_sleep(r);
    }
    W(c->pd + PD_CPR) = (u16)pid;
    sig = W(c->proc + P_SIGNAL);
    if (sig != 0 && sig != SIG_WAKE && sig < SIG_DEADLY_END) {
        return (long)sig;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     data_signal
// Description:  Sends the signal armed with SS_SSIG, if there is one, and disarms it.
// Parameter:    u32 pb                           pipe block
// Return:       -
//-------------------------------------------------------------------------------------------------
static void data_signal(u32 pb)
{
    u32 r[5];

    if (W(pb + PB_SPID) != 0) {
        r[K_D0] = W(pb + PB_SPID);
        r[K_D1] = W(pb + PB_SSIG);
        W(pb + PB_SPID) = 0;
        q9pipe_k_send(r);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     do_open
// Description:  Q$Open and Q$Create: "/pipe" makes a new anonymous pipe, "/pipe/name" joins the
//               named pipe or creates it.
// Parameter:    struct pipe_ctx *c               call context
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long do_open(struct pipe_ctx *c)
{
    u32 pd;
    u32 p;
    u32 r[5];
    u32 name;
    u32 len;
    u32 i;
    u32 pb;
    u32 q;
    u32 ok;
    long e;

    pd = c->pd;
    L(pd + PD_PIPE) = 0;
    if ((B(pd + PD_MODE) & MODE_DIR) != 0) {
        return Q9_ERR_BMODE;            // no directories
    }
    p = L(c->regs + R_A0);
    r[K_A0] = p;
    e = q9pipe_k_prsnam(r);             // device name
    if (e != 0) {
        return Q9_ERR_BPNAM;
    }
    p = r[K_A1];
    name = 0;
    len = 0;
    if (B(p) == '/') {
        r[K_A0] = p;
        e = q9pipe_k_prsnam(r);
        if (e != 0) {
            return Q9_ERR_BPNAM;
        }
        name = r[K_A0];
        len = r[K_D1] & 0xffff;
        p = r[K_A1];
        if (len > PIPE_NAME_MAX) {
            return Q9_ERR_BPNAM;
        }
    }
    // a named pipe that exists already
    if (len != 0) {
        for (q = first_path(pd); q != 0; q = L(q + PD_PATHS)) {
            pb = L(q + PD_PIPE);
            if (q == pd || pb == 0 || B(pb + PB_NAME + len) != 0) {
                continue;
            }
            ok = 1;
            for (i = 0; i < len; i = i + 1) {
                if ((B(pb + PB_NAME + i) | CASE_BIT) != (B(name + i) | CASE_BIT)) {
                    ok = 0;
                    break;
                }
            }
            if (ok != 0) {
                L(pd + PD_PIPE) = pb;
                L(c->regs + R_A0) = p;
                return 0;
            }
        }
    }
    r[K_D0] = PIPE_BLOCK;
    e = q9pipe_k_srqmem(r);
    if (e != 0) {
        return e;
    }
    pb = r[K_A2];
    for (i = 0; i < PB_DATA; i = i + 4) {
        L(pb + i) = 0;
    }
    L(pb + PB_SIZE) = PIPE_DATA;
    for (i = 0; i < len; i = i + 1) {
        B(pb + PB_NAME + i) = B(name + i);
    }
    L(pd + PD_PIPE) = pb;
    L(c->regs + R_A0) = p;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_read
// Description:  Q$Read and Q$ReadLn. Returns Q9_ERR_EOF if the pipe is empty and nobody can write
//               any more; the caller's D1 receives the number of bytes read.
// Parameter:    struct pipe_ctx *c               call context
//               int line                         1: stop after a carriage return
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long do_read(struct pipe_ctx *c, int line)
{
    u32 pd;
    u32 pb;
    u32 want;
    u32 done;
    u32 dst;
    u32 head;
    u32 size;
    u32 ch;
    long e;

    pd = c->pd;
    pb = L(pd + PD_PIPE);
    want = L(c->regs + R_D1);
    dst = L(c->regs + R_A0);
    size = L(pb + PB_SIZE);
    done = 0;
    L(c->regs + R_D1) = 0;
    if (want == 0) {
        return 0;
    }
    for (;;) {
        while (L(pb + PB_COUNT) != 0 && done < want) {
            head = L(pb + PB_HEAD);
            ch = B(pb + PB_DATA + head);
            head = head + 1;
            if (head >= size) {
                head = 0;
            }
            L(pb + PB_HEAD) = head;
            L(pb + PB_COUNT) = L(pb + PB_COUNT) - 1;
            B(dst + done) = (u8)ch;
            done = done + 1;
            if (line != 0 && ch == CHAR_CR) {
                want = done;
            }
        }
        if (done != 0) {
            wake(pb + PB_WPID);
            if (done >= want || line == 0) {
                break;
            }
        }
        // empty: is anybody left who could write?
        if (users(pd, pb) <= (u32)W(pb + PB_RWAIT) + 1) {
            if (done == 0) {
                return Q9_ERR_EOF;
            }
            break;
        }
        W(pb + PB_RWAIT) = (u16)(W(pb + PB_RWAIT) + 1);
        e = block(c, pb + PB_RPID);
        W(pb + PB_RWAIT) = (u16)(W(pb + PB_RWAIT) - 1);
        if (e != 0) {
            L(c->regs + R_D1) = done;
            return e;
        }
    }
    L(c->regs + R_D1) = done;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_write
// Description:  Q$Write and Q$WritLn. Returns Q9_ERR_WRITE if the pipe is full and nobody can read
//               any more; the caller's D1 receives the number of bytes written.
// Parameter:    struct pipe_ctx *c               call context
//               int line                         1: stop after a carriage return
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long do_write(struct pipe_ctx *c, int line)
{
    u32 pd;
    u32 pb;
    u32 want;
    u32 done;
    u32 src;
    u32 tail;
    u32 size;
    u32 ch;
    long e;

    pd = c->pd;
    pb = L(pd + PD_PIPE);
    want = L(c->regs + R_D1);
    src = L(c->regs + R_A0);
    size = L(pb + PB_SIZE);
    done = 0;
    while (done < want) {
        while (L(pb + PB_COUNT) < size && done < want) {
            ch = B(src + done);
            tail = L(pb + PB_TAIL);
            B(pb + PB_DATA + tail) = (u8)ch;
            tail = tail + 1;
            if (tail >= size) {
                tail = 0;
            }
            L(pb + PB_TAIL) = tail;
            L(pb + PB_COUNT) = L(pb + PB_COUNT) + 1;
            done = done + 1;
            if (line != 0 && ch == CHAR_CR) {
                want = done;
            }
        }
        if (done != 0) {
            wake(pb + PB_RPID);
            data_signal(pb);
        }
        if (done >= want) {
            break;
        }
        // full: is anybody left who could read?
        if (users(pd, pb) <= (u32)W(pb + PB_WWAIT) + 1) {
            L(c->regs + R_D1) = done;
            return Q9_ERR_WRITE;
        }
        W(pb + PB_WWAIT) = (u16)(W(pb + PB_WWAIT) + 1);
        e = block(c, pb + PB_WPID);
        W(pb + PB_WWAIT) = (u16)(W(pb + PB_WWAIT) - 1);
        if (e != 0) {
            L(c->regs + R_D1) = done;
            return e;
        }
    }
    L(c->regs + R_D1) = done;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_getstat
// Description:  Q$GetStt: SS_READY (bytes waiting in D1), SS_SIZE (bytes in D2), SS_EOF; SS_OPT
//               and SS_DEVNM are accepted without data.
// Parameter:    struct pipe_ctx *c               call context
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long do_getstat(struct pipe_ctx *c)
{
    u32 pb;
    u32 code;

    pb = L(c->pd + PD_PIPE);
    code = W(c->regs + R_D1 + R_LOW_WORD);
    if (code == SS_OPT || code == SS_DEVNM) {
        return 0;
    }
    if (code == SS_READY) {
        if (L(pb + PB_COUNT) == 0) {
            return Q9_ERR_NOTRDY;
        }
        L(c->regs + R_D1) = L(pb + PB_COUNT);
        return 0;
    }
    if (code == SS_SIZE) {
        L(c->regs + R_D2) = L(pb + PB_COUNT);
        return 0;
    }
    if (code == SS_EOF) {
        if (L(pb + PB_COUNT) == 0 && users(c->pd, pb) <= 1) {
            return Q9_ERR_EOF;
        }
        L(c->regs + R_D1) = 0;
        return 0;
    }
    return Q9_ERR_UNKSVC;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_setstat
// Description:  Q$SetStt: SS_SSIG arms a signal for arriving data (sent at once if data is
//               waiting), SS_RELEA disarms it; SS_OPT and SS_SIZE are accepted.
// Parameter:    struct pipe_ctx *c               call context
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long do_setstat(struct pipe_ctx *c)
{
    u32 r[5];
    u32 pb;
    u32 code;

    pb = L(c->pd + PD_PIPE);
    code = W(c->regs + R_D1 + R_LOW_WORD);
    if (code == SS_OPT || code == SS_SIZE) {
        return 0;
    }
    if (code == SS_SSIG) {
        if (L(pb + PB_COUNT) != 0) {
            r[K_D0] = W(c->proc + P_ID);
            r[K_D1] = W(c->regs + R_D2 + R_LOW_WORD);
            q9pipe_k_send(r);           // data is there already
            return 0;
        }
        W(pb + PB_SPID) = W(c->proc + P_ID);
        W(pb + PB_SSIG) = W(c->regs + R_D2 + R_LOW_WORD);
        return 0;
    }
    if (code == SS_RELEA) {
        if (W(pb + PB_SPID) == W(c->proc + P_ID)) {
            W(pb + PB_SPID) = 0;
        }
        return 0;
    }
    return Q9_ERR_UNKSVC;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_close
// Description:  Q$Close: wakes the other side (it may now see the end) and frees the pipe block
//               when its last path is gone. The I/O manager unlinks the path descriptor from the
//               device list only after this call, so this path still counts here.
// Parameter:    struct pipe_ctx *c               call context
// Return:       long                             0
//-------------------------------------------------------------------------------------------------
static long do_close(struct pipe_ctx *c)
{
    u32 r[5];
    u32 pd;
    u32 pb;
    u32 p;
    u32 other;

    pd = c->pd;
    pb = L(pd + PD_PIPE);
    if (pb == 0) {
        return 0;
    }
    wake(pb + PB_RPID);
    wake(pb + PB_WPID);
    if (W(pd + PD_COUNT) != 0) {
        return 0;
    }
    other = 0;
    for (p = first_path(pd); p != 0; p = L(p + PD_PATHS)) {
        if (p != pd && L(p + PD_PIPE) == pb) {
            other = 1;
        }
    }
    L(pd + PD_PIPE) = 0;
    if (other == 0) {
        r[K_D0] = PIPE_BLOCK;
        r[K_A2] = pb;
        q9pipe_k_srtmem(r);
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9pipe_dispatch
// Description:  File manager entry, called from q9pipe_68k_entry.a.
// Parameter:    long op                          entry number (OP_*)
//               u32 pd                           path descriptor
//               u32 proc                         process descriptor of the caller
//               u32 regs                         register frame of the caller
//               u32 glob                         system globals
// Return:       long                             0 or the error number for the caller
//-------------------------------------------------------------------------------------------------
long q9pipe_dispatch(long op, u32 pd, u32 proc, u32 regs, u32 glob)
{
    struct pipe_ctx ctx;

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
    if (L(pd + PD_PIPE) == 0) {
        return Q9_ERR_BMODE;
    }
    if (op == OP_READ) {
        return do_read(&ctx, 0);
    }
    if (op == OP_READLN) {
        return do_read(&ctx, 1);
    }
    if (op == OP_WRITE) {
        return do_write(&ctx, 0);
    }
    if (op == OP_WRITLN) {
        return do_write(&ctx, 1);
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
    if (op == OP_MAKDIR || op == OP_CHGDIR || op == OP_DELETE) {
        return Q9_ERR_BMODE;
    }
    return Q9_ERR_UNKSVC;
}
