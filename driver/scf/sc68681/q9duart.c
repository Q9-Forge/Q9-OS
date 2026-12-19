//-------------------------------------------------------------------------------------------------
// File:         q9duart.c
//
// Description:  SCF driver for channel A of a 68681 DUART (console), module sc68681: input by
//               interrupt into a ring buffer with keyboard signals, output by polling. Entered
//               through q9duart_68k_entry.a.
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
//   - duart_entry(op, a1, stat, d0, proc, regs, glob) serves the six driver entries,
//     duart_irq(stat, port, glob) the interrupt.
//   - The DUART registers sit on even addresses (channel A).
//   - The input ring lives in the static storage and is filled by the interrupt routine; Read
//     sleeps while it is empty.
//   - No multiply or divide, no global variables.

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;

// Memory access. QCC reads "B(name) & x" with a bare variable name as a cast of "&x"; write
// "x & B(name)" instead.
#define B(a) *(u8 *)(a)
#define W(a) *(u16 *)(a)
#define L(a) *(u32 *)(a)

// Q9 error numbers
#define Q9_ERR_UNKSVC   208         // unknown status code
#define Q9_ERR_NOTRDY   246         // no input ready

// Register frame of the caller, process descriptor
#define R_D1            4           // D1 in the register frame
#define R_D2            8           // D2 in the register frame
#define R_LOW_WORD      2           // low word of a long register
#define P_ID            0           // process ID
#define P_STATE         28          // process state
#define P_SIGNAL        38          // pending signal
#define P_STATE_CONDEMN 2           // P_STATE: process condemned

// Device descriptor
#define M_VECTOR        0x34        // interrupt vector
#define M_IRQLVL        0x35        // interrupt level
#define M_PRIOR         0x36        // interrupt polling priority

// SCF part of the static storage
#define V_PORT          0           // port address
#define V_LPRC          4           // last process that used the device
#define V_BUSY          6           // busy process
#define V_WAKE          8           // process to wake
#define V_DEV2          46          // echo device (static storage)
#define V_PAUS          52          // pause request
#define V_INTR          53          // keyboard interrupt character
#define V_QUIT          54          // keyboard quit character
#define V_PCHR          55          // pause character
#define V_XON           57          // XON character
#define V_XOFF          58          // XOFF character
// Driver part of the static storage
#define V_HEAD          96          // word: next byte to read
#define V_TAIL          98          // word: next byte to write
#define V_CNT           100         // word: bytes in the ring
#define V_SPID          102         // word: process to signal on input
#define V_SSIG          104         // word: that signal
#define V_HOLD          106         // byte: output stopped by XOFF
#define V_IMR           107         // byte: copy of the interrupt mask
#define V_RING          128         // input ring
#define RING_SIZE       16384       // size of the ring (static storage 128 + 16384 = 16512 bytes)

// DUART registers (offsets from the port) and bits
#define D_SR            2           // status register A
#define D_RHR           6           // receive holding register A
#define D_THR           6           // transmit holding register A
#define D_IMR           10          // interrupt mask register
#define D_IVR           24          // interrupt vector register
#define SR_RXRDY        0x01        // SR: character received
#define SR_TXRDY        0x04        // SR: transmitter ready
#define IM_RXRDYA       0x02        // IMR: receiver A interrupt

// Status codes
#define SS_OPT          0           // path options
#define SS_READY        1           // input ready
#define SS_EOF          6           // end of file
#define SS_SSIG         26          // signal on input
#define SS_RELEA        27          // release SS_SSIG
#define SS_OPEN         42          // path opened
#define SS_CLOSE        43          // path closed

// Signals
#define SIG_WAKE        1           // wake-up
#define SIG_ABORT       2           // keyboard quit
#define SIG_INTRPT      3           // keyboard interrupt
#define SIG_DEADLY_END  32          // signals below this number (except SIG_WAKE) end a read

#define TX_SPIN         100000      // polls for the transmitter or XON before sending anyway

// Entry numbers
#define OP_INIT         0
#define OP_READ         1
#define OP_WRITE        2
#define OP_GETSTAT      3
#define OP_SETSTAT      4
#define OP_TERM         5

// Kernel register block for duart_k_irq: D0, D1, A0, A1, A2, A3
#define K_D0            0
#define K_D1            1
#define K_A0            2
#define K_A1            3
#define K_A2            4
#define K_A3            5

// q9duart_68k_entry.a (no "extern": that would select another calling convention)
long duart_k_send(u32 pid, u32 sig, u32 glob);
long duart_k_sleep(void);
long duart_k_irq(u32 *r);
u32 duart_irq_addr(void);

//-------------------------------------------------------------------------------------------------
// Function:     send
// Description:  Sends a signal to a process; usable from the interrupt routine.
// Parameter:    u32 pid                          process ID (0: nothing is sent)
//               u32 sig                          signal
//               u32 glob                         system globals
// Return:       -
//-------------------------------------------------------------------------------------------------
static void send(u32 pid, u32 sig, u32 glob)
{
    if (pid != 0) {
        duart_k_send(pid, sig, glob);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     put_tx
// Description:  Waits for the transmitter (at most TX_SPIN polls) and sends one character.
// Parameter:    u32 port                         DUART base address
//               u32 ch                           character
// Return:       -
//-------------------------------------------------------------------------------------------------
static void put_tx(u32 port, u32 ch)
{
    u32 n;

    for (n = 0; n < TX_SPIN; n = n + 1) {
        if ((SR_TXRDY & B(port + D_SR)) != 0) {
            break;
        }
    }
    B(port + D_THR) = (u8)ch;
}

//-------------------------------------------------------------------------------------------------
// Function:     duart_irq
// Description:  Interrupt routine: moves received characters into the ring. Interrupt, quit and
//               pause characters are acted on here and not stored; XON/XOFF restart and stop
//               the output.
// Parameter:    u32 stat                         static storage
//               u32 port                         DUART base address
//               u32 glob                         system globals
// Return:       long                             1 if the interrupt was ours, else 0
//-------------------------------------------------------------------------------------------------
long duart_irq(u32 stat, u32 port, u32 glob)
{
    u32 ch;
    u32 tail;
    u32 dev2;
    long mine;

    mine = 0;
    while ((SR_RXRDY & B(port + D_SR)) != 0) {
        mine = 1;
        ch = B(port + D_RHR);
        if (ch == 0) {
            // null characters are data
        } else if (ch == B(stat + V_INTR)) {
            send(W(stat + V_LPRC), SIG_INTRPT, glob);
            continue;
        } else if (ch == B(stat + V_QUIT)) {
            send(W(stat + V_LPRC), SIG_ABORT, glob);
            continue;
        } else if (ch == B(stat + V_PCHR)) {
            dev2 = L(stat + V_DEV2);
            if (dev2 != 0) {
                B(dev2 + V_PAUS) = 1;
            }
            continue;
        } else if (ch == B(stat + V_XOFF)) {
            B(stat + V_HOLD) = 1;
            continue;
        } else if (ch == B(stat + V_XON)) {
            B(stat + V_HOLD) = 0;
            continue;
        }
        if (W(stat + V_CNT) < RING_SIZE) {
            tail = W(stat + V_TAIL);
            B(stat + V_RING + tail) = (u8)ch;
            tail = tail + 1;
            if (tail >= RING_SIZE) {
                tail = 0;
            }
            W(stat + V_TAIL) = (u16)tail;
            W(stat + V_CNT) = (u16)(W(stat + V_CNT) + 1);
        }
        if (W(stat + V_SPID) != 0) {
            send(W(stat + V_SPID), W(stat + V_SSIG), glob);
            W(stat + V_SPID) = 0;
        }
    }
    if (mine != 0 && W(stat + V_WAKE) != 0) {
        send(W(stat + V_WAKE), SIG_WAKE, glob);
        W(stat + V_WAKE) = 0;
    }
    return mine;
}

//-------------------------------------------------------------------------------------------------
// Function:     take
// Description:  Takes one character out of the ring. The interrupt routine only appends; the
//               count is changed with the receiver interrupt masked, so both sides agree.
// Parameter:    u32 stat                         static storage
// Return:       long                             character, or -1 if the ring is empty
//-------------------------------------------------------------------------------------------------
static long take(u32 stat)
{
    u32 head;
    u32 port;
    long ch;

    if (W(stat + V_CNT) == 0) {
        return -1;
    }
    port = L(stat + V_PORT);
    B(port + D_IMR) = 0;
    head = W(stat + V_HEAD);
    ch = B(stat + V_RING + head);
    head = head + 1;
    if (head >= RING_SIZE) {
        head = 0;
    }
    W(stat + V_HEAD) = (u16)head;
    W(stat + V_CNT) = (u16)(W(stat + V_CNT) - 1);
    B(port + D_IMR) = B(stat + V_IMR);
    return ch;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_read
// Description:  Reads one character; sleeps while the ring is empty.
// Parameter:    u32 stat                         static storage
//               u32 proc                         process descriptor of the caller
// Return:       long                             character, or -(signal) for a deadly signal
//-------------------------------------------------------------------------------------------------
static long do_read(u32 stat, u32 proc)
{
    long ch;
    u32 sig;

    for (;;) {
        ch = take(stat);
        if (ch >= 0) {
            return ch;
        }
        W(stat + V_WAKE) = W(proc + P_ID);
        if (W(stat + V_CNT) == 0) {
            duart_k_sleep();
        }
        W(stat + V_WAKE) = 0;
        sig = W(proc + P_SIGNAL);
        if (sig != 0 && sig != SIG_WAKE && sig < SIG_DEADLY_END) {
            return -(long)sig;
        }
        if ((P_STATE_CONDEMN & B(proc + P_STATE)) != 0) {
            return -(long)SIG_ABORT;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     do_init
// Description:  Programs the DUART and installs the interrupt routine (Q$IRQ).
// Parameter:    u32 desc                         device descriptor
//               u32 stat                         static storage
// Return:       long                             0 or -(error number)
//-------------------------------------------------------------------------------------------------
static long do_init(u32 desc, u32 stat)
{
    u32 r[6];
    u32 port;
    long e;

    port = L(stat + V_PORT);
    W(stat + V_HEAD) = 0;
    W(stat + V_TAIL) = 0;
    W(stat + V_CNT) = 0;
    B(port + D_IMR) = 0;
    r[K_D0] = B(desc + M_VECTOR);
    r[K_D1] = B(desc + M_PRIOR);
    r[K_A0] = duart_irq_addr();
    r[K_A2] = stat;
    r[K_A3] = port;
    e = duart_k_irq(r);
    if (e != 0) {
        return -e;
    }
    B(port + D_IVR) = B(desc + M_VECTOR);
    B(stat + V_IMR) = IM_RXRDYA;
    B(port + D_IMR) = IM_RXRDYA;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_term
// Description:  Masks the interrupt and removes the interrupt routine.
// Parameter:    u32 desc                         device descriptor
//               u32 stat                         static storage
// Return:       long                             0
//-------------------------------------------------------------------------------------------------
static long do_term(u32 desc, u32 stat)
{
    u32 r[6];
    u32 port;

    port = L(stat + V_PORT);
    if (port != 0) {
        B(port + D_IMR) = 0;
    }
    B(stat + V_IMR) = 0;
    r[K_D0] = B(desc + M_VECTOR);
    r[K_D1] = 0;
    r[K_A0] = 0;
    r[K_A2] = stat;
    r[K_A3] = port;
    duart_k_irq(r);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     duart_entry
// Description:  Driver entry, called from q9duart_68k_entry.a.
// Parameter:    long op                          OP_INIT .. OP_TERM
//               u32 a1                           device descriptor (Init, Term) or path descriptor
//               u32 stat                         static storage
//               u32 d0                           character (Write) or status code
//               u32 proc                         process descriptor of the caller
//               u32 regs                         register frame of the caller
//               u32 glob                         system globals
// Return:       long                             >= 0 on success (Read: the character), else
//                                                -(error number)
//-------------------------------------------------------------------------------------------------
long duart_entry(long op, u32 a1, u32 stat, u32 d0, u32 proc, u32 regs, u32 glob)
{
    u32 port;
    u32 code;
    u32 n;

    port = L(stat + V_PORT);
    if (op == OP_READ) {
        return do_read(stat, proc);
    }
    if (op == OP_WRITE) {
        for (n = 0; n < TX_SPIN && B(stat + V_HOLD) != 0; n = n + 1) {
            // stopped by XOFF
        }
        put_tx(port, d0 & 0xff);
        return 0;
    }
    if (op == OP_GETSTAT) {
        code = d0 & 0xffff;
        if (code == SS_READY) {
            if (W(stat + V_CNT) == 0) {
                return -(long)Q9_ERR_NOTRDY;
            }
            L(regs + R_D1) = W(stat + V_CNT);
            return 0;
        }
        if (code == SS_OPT || code == SS_EOF) {
            return 0;
        }
        return -(long)Q9_ERR_UNKSVC;
    }
    if (op == OP_SETSTAT) {
        code = d0 & 0xffff;
        if (code == SS_SSIG) {
            if (W(stat + V_CNT) != 0) {
                send(W(proc + P_ID), W(regs + R_D2 + R_LOW_WORD), glob);
            } else {
                W(stat + V_SSIG) = W(regs + R_D2 + R_LOW_WORD);
                W(stat + V_SPID) = W(proc + P_ID);
            }
            return 0;
        }
        if (code == SS_RELEA) {
            if (W(stat + V_SPID) == W(proc + P_ID)) {
                W(stat + V_SPID) = 0;
            }
            return 0;
        }
        if (code == SS_OPT || code == SS_OPEN || code == SS_CLOSE) {
            return 0;
        }
        return -(long)Q9_ERR_UNKSVC;
    }
    if (op == OP_INIT) {
        return do_init(a1, stat);
    }
    if (op == OP_TERM) {
        return do_term(a1, stat);
    }
    return -(long)Q9_ERR_UNKSVC;
}
