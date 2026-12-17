//-------------------------------------------------------------------------------------------------
// File:         q9wm_gs.c
//
// Description:  Layout of the static storage of the graphics device and of the bitmap blocks
//               (docs/spec.md, 6.2 - 6.5). Every access of q9wm to this memory goes through the
//               functions here, so that a later driver interface only replaces this file.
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

#include "q9wm.h"

// Terminal part: device static storage and every bitmap block (spec 6.2)
#define T_LPRC          0x04        // owner; receives the keyboard signals
#define T_BUSY          0x06        // process using it, 0 = free
#define T_WAKE          0x08        // process to wake on input
#define T_LINE          0x33        // lines until the page pause
#define T_PAUS          0x34        // pause requested
#define T_INTR          0x35        // interrupt character
#define T_QUIT          0x36        // quit character
#define T_PCHR          0x37        // pause character
#define T_XON           0x39        // X-ON character
#define T_XOFF          0x3A        // X-OFF character
#define T_INCNT         0x54        // characters in the input buffer
#define T_INNXT         0x5A        // next free place in the input buffer
#define T_INBUF         0x5E        // input ring buffer
#define T_INSIZE        256         // its size
#define T_SIGPRC        0x15E       // process to signal on input, 0 = none
#define T_SIGCOD        0x160       // its signal code
#define T_XOFFED        0x16A       // X-OFF received (tested as a word)
#define T_WAKE2         0x16C       // second waiting process, set by the driver

// Device static storage only (spec 6.3, 6.4)
#define G_READER        0x176       // keyboard reader: process descriptor, 0 = none
#define G_KBDPATH       0x1CE       // system path of the keyboard device, GS_NOPATH = none
#define G_SWITCH        0x1D4       // focus switch character (low byte of the word)
#define G_SWITCH_CHAR   0x1D5
#define G_SHUTCNT       0x1EC       // display shut-off counter, 0 = display off
#define G_SHUTTIME      0x1EE       // display shut-off time, 0 = never
#define G_FOCUS         0x20E       // bitmap block of the window with the focus
#define G_FMODE         0x212       // focus mode (word); high byte negative = fixed
#define G_FON           0x213       // low byte: non-zero = keys go to G_FOCUS
#define G_FKOFS         0x214       // offset of the function key pointer in a bitmap block
#define G_IRQSR         0x282       // SR value that masks the device interrupts
#define G_BMTAB         0x38E       // bitmap table: GS_NBITMAP pointers
#define G_FKDEF         0x7F4C      // default function key table of the keyboard driver
#define G_AXOUT         0x7F50      // auxiliary ring buffer: next character out
#define G_AXIN          0x7F54      // next free place
#define G_AXEND         0x7F58      // end of the buffer
#define G_AXBUF         0x7F5C      // the buffer
#define G_AXSIZE        64          // its size
#define G_AXCNT         0x7F9C      // characters in the buffer
#define G_AXMODE        0x7F9E      // non-zero: auxiliary mode
#define G_AXSPRC        0x7FA0      // process to signal, 0 = none
#define G_AXSIG         0x7FA2      // its signal code

// Bitmap block (spec 6.5)
#define B_FKEYS         0x198       // function key table of the bitmap
#define B_DESC          0x19C       // bitmap descriptor
#define BD_COLS         0x06        // descriptor: columns
#define BD_ROWS         0x08        // descriptor: rows
#define BD_BPP          0x0A        // descriptor: bits per pixel
#define BD_NAME         0x74        // descriptor: name
#define BD_ATTR         0x98        // descriptor: attributes
#define BD_OWNER        0x9A        // descriptor: owner
#define BD_DATE         0x9C        // descriptor: creation date and time

#define PTR_SHIFT       2           // index to byte offset in a pointer table
#define FMODE_FIXED_BIT 0x80        // G_FMODE high byte: focus fixed

//-------------------------------------------------------------------------------------------------
// Function:     gs_busy
// Description:  Process that uses a target.
// Parameter:    uint32_t t                       target
// Return:       uint32_t                         process id, 0 = free
//-------------------------------------------------------------------------------------------------
uint32_t gs_busy(uint32_t t)
{
    return W(t + T_BUSY);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_busy
// Description:  Set or clear the process that uses a target.
// Parameter:    uint32_t t                       target
//               uint32_t pid                     process id, 0 = free
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_busy(uint32_t t, uint32_t pid)
{
    W(t + T_BUSY) = (uint16_t)pid;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_claim
// Description:  Take a free target for a process: user, owner and the special characters of the
//               path (spec 3.5).
// Parameter:    uint32_t t                       target
//               uint32_t pid                     process id
//               uint32_t pd                      path descriptor
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_claim(uint32_t t, uint32_t pid, uint32_t pd)
{
    W(t + T_BUSY) = (uint16_t)pid;
    W(t + T_LPRC) = (uint16_t)pid;
    gs_set_chars(t, pd);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_owner
// Description:  Owner of a target; it receives the keyboard signals.
// Parameter:    uint32_t t                       target
// Return:       uint32_t                         process id, 0 = none
//-------------------------------------------------------------------------------------------------
uint32_t gs_owner(uint32_t t)
{
    return W(t + T_LPRC);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_owner
// Description:  Set the owner of a target.
// Parameter:    uint32_t t                       target
//               uint32_t pid                     process id, 0 = none
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_owner(uint32_t t, uint32_t pid)
{
    W(t + T_LPRC) = (uint16_t)pid;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_chars
// Description:  Copy the special characters of a path into a target, where the keyboard input
//               finds them.
// Parameter:    uint32_t t                       target
//               uint32_t pd                      path descriptor
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_chars(uint32_t t, uint32_t pd)
{
    B(t + T_PCHR) = B(pd + PD_PSC);
    B(t + T_INTR) = B(pd + PD_INT);
    B(t + T_QUIT) = B(pd + PD_QUT);
    B(t + T_XON) = B(pd + PD_XON);
    B(t + T_XOFF) = B(pd + PD_XOFF);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_clear_wake
// Description:  No process waits for input of a target any more.
// Parameter:    uint32_t t                       target
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_clear_wake(uint32_t t)
{
    W(t + T_WAKE) = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_wake
// Description:  Register a process to wake on input or X-ON.
// Parameter:    uint32_t t                       target
//               uint32_t pid                     process id
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_wake(uint32_t t, uint32_t pid)
{
    W(t + T_WAKE) = (uint16_t)pid;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_line
// Description:  Restart the page line counter of a target.
// Parameter:    uint32_t t                       target
//               uint32_t n                       lines per page
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_line(uint32_t t, uint32_t n)
{
    B(t + T_LINE) = (uint8_t)n;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_count_line
// Description:  Count one line of the page pause down.
// Parameter:    uint32_t t                       target
// Return:       uint32_t                         lines left, 0 = page full
//-------------------------------------------------------------------------------------------------
uint32_t gs_count_line(uint32_t t)
{
    uint32_t n;

    n = (B(t + T_LINE) - 1) & 0xFF;
    B(t + T_LINE) = (uint8_t)n;
    return n;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_pause
// Description:  Tell whether the keyboard input asked output to pause.
// Parameter:    uint32_t t                       target
// Return:       uint32_t                         non-zero if a pause is requested
//-------------------------------------------------------------------------------------------------
uint32_t gs_pause(uint32_t t)
{
    return B(t + T_PAUS);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_pause
// Description:  Request or clear the output pause.
// Parameter:    uint32_t t                       target
//               uint32_t ch                      pause character, 0 = clear
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_pause(uint32_t t, uint32_t ch)
{
    B(t + T_PAUS) = (uint8_t)ch;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_xoff
// Description:  Tell whether output is stopped by X-OFF.
// Parameter:    uint32_t t                       target
// Return:       uint32_t                         non-zero while stopped
//-------------------------------------------------------------------------------------------------
uint32_t gs_xoff(uint32_t t)
{
    return W(t + T_XOFFED);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_xoff
// Description:  Stop or release output.
// Parameter:    uint32_t t                       target
//               uint32_t on                      non-zero = stop
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_xoff(uint32_t t, uint32_t on)
{
    if (on != 0) {
        B(t + T_XOFFED) = 0xFF;
    } else {
        B(t + T_XOFFED) = 0;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_special
// Description:  Classify a key by the special characters of a target.
// Parameter:    uint32_t t                       target
//               uint32_t ch                      key, not 0
// Return:       uint32_t                         PD_INT, PD_QUT, PD_PSC, PD_XON, PD_XOFF or 0
//-------------------------------------------------------------------------------------------------
uint32_t gs_special(uint32_t t, uint32_t ch)
{
    if (ch == B(t + T_INTR)) {
        return PD_INT;
    }
    if (ch == B(t + T_QUIT)) {
        return PD_QUT;
    }
    if (ch == B(t + T_PCHR)) {
        return PD_PSC;
    }
    if (ch == B(t + T_XON)) {
        return PD_XON;
    }
    if (ch == B(t + T_XOFF)) {
        return PD_XOFF;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_input_put
// Description:  Store a key in the input ring buffer of a target.
// Parameter:    uint32_t t                       target
//               uint32_t ch                      key
// Return:       int32_t                          1 if stored, 0 if the buffer is full
//-------------------------------------------------------------------------------------------------
int32_t gs_input_put(uint32_t t, uint32_t ch)
{
    uint32_t p;

    if (W(t + T_INCNT) >= T_INSIZE) {
        return 0;
    }
    p = L(t + T_INNXT);
    B(p) = (uint8_t)ch;
    p = p + 1;
    if (p >= t + T_INBUF + T_INSIZE) {
        p = t + T_INBUF;
    }
    L(t + T_INNXT) = p;
    W(t + T_INCNT) = (uint16_t)(W(t + T_INCNT) + 1);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_take_ssig
// Description:  Take the process registered for a signal on input (once).
// Parameter:    uint32_t t                       target
//               uint32_t *sig                    receives its signal code
// Return:       uint32_t                         process id, 0 = none
//-------------------------------------------------------------------------------------------------
uint32_t gs_take_ssig(uint32_t t, uint32_t *sig)
{
    uint32_t pid;

    pid = W(t + T_SIGPRC);
    if (pid != 0) {
        *sig = W(t + T_SIGCOD);
        W(t + T_SIGPRC) = 0;
    }
    return pid;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_take_wake
// Description:  Take the process waiting for input; both waiting fields are cleared.
// Parameter:    uint32_t t                       target
// Return:       uint32_t                         process id, 0 = none
//-------------------------------------------------------------------------------------------------
uint32_t gs_take_wake(uint32_t t)
{
    uint32_t pid;

    pid = W(t + T_WAKE);
    if (pid != 0) {
        W(t + T_WAKE) = 0;
        W(t + T_WAKE2) = 0;
    }
    return pid;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_bitmap
// Description:  Entry of the bitmap table.
// Parameter:    uint32_t stat                    device static storage
//               uint32_t ix                      index
// Return:       uint32_t                         bitmap block, 0 = free or index out of range
//-------------------------------------------------------------------------------------------------
uint32_t gs_bitmap(uint32_t stat, uint32_t ix)
{
    if (ix >= GS_NBITMAP) {
        return 0;
    }
    return L(stat + G_BMTAB + (ix << PTR_SHIFT));
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_kbd_path
// Description:  System path of the keyboard device.
// Parameter:    uint32_t stat                    device static storage
// Return:       uint32_t                         path number, GS_NOPATH = none
//-------------------------------------------------------------------------------------------------
uint32_t gs_kbd_path(uint32_t stat)
{
    return W(stat + G_KBDPATH);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_kbd_path
// Description:  Store the system path of the keyboard device.
// Parameter:    uint32_t stat                    device static storage
//               uint32_t path                    path number, GS_NOPATH = none
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_kbd_path(uint32_t stat, uint32_t path)
{
    W(stat + G_KBDPATH) = (uint16_t)path;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_reader
// Description:  Process inside QSS_KbdRun.
// Parameter:    uint32_t stat                    device static storage
// Return:       uint32_t                         process descriptor, 0 = none
//-------------------------------------------------------------------------------------------------
uint32_t gs_reader(uint32_t stat)
{
    return L(stat + G_READER);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_reader
// Description:  Register or clear the keyboard reader.
// Parameter:    uint32_t stat                    device static storage
//               uint32_t proc                    process descriptor, 0 = none
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_reader(uint32_t stat, uint32_t proc)
{
    L(stat + G_READER) = proc;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_switch
// Description:  Store the focus switch character.
// Parameter:    uint32_t stat                    device static storage
//               uint32_t ch                      character (low byte used)
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_switch(uint32_t stat, uint32_t ch)
{
    W(stat + G_SWITCH) = (uint16_t)ch;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_switch
// Description:  Focus switch character.
// Parameter:    uint32_t stat                    device static storage
// Return:       uint32_t                         character
//-------------------------------------------------------------------------------------------------
uint32_t gs_switch(uint32_t stat)
{
    return B(stat + G_SWITCH_CHAR);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_focus_mode
// Description:  Store the focus mode word.
// Parameter:    uint32_t stat                    device static storage
//               uint32_t mode                    GS_FOCUS_FIXED, GS_FOCUS_OFF or GS_FOCUS_ON
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_focus_mode(uint32_t stat, uint32_t mode)
{
    W(stat + G_FMODE) = (uint16_t)mode;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_focus_fixed
// Description:  Tell whether the focus is fixed (switch character inactive).
// Parameter:    uint32_t stat                    device static storage
// Return:       uint32_t                         non-zero if fixed
//-------------------------------------------------------------------------------------------------
uint32_t gs_focus_fixed(uint32_t stat)
{
    return B(stat + G_FMODE) & FMODE_FIXED_BIT;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_focus_on
// Description:  Tell whether keys go to the window with the focus.
// Parameter:    uint32_t stat                    device static storage
// Return:       uint32_t                         non-zero: focus window, 0: console
//-------------------------------------------------------------------------------------------------
uint32_t gs_focus_on(uint32_t stat)
{
    return B(stat + G_FON);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_toggle_focus
// Description:  Switch the keys between the focus window and the console.
// Parameter:    uint32_t stat                    device static storage
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_toggle_focus(uint32_t stat)
{
    B(stat + G_FON) = (uint8_t)(B(stat + G_FON) ^ 0xFF);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_focus
// Description:  Bitmap block of the window with the focus (set by the driver).
// Parameter:    uint32_t stat                    device static storage
// Return:       uint32_t                         bitmap block, 0 = none
//-------------------------------------------------------------------------------------------------
uint32_t gs_focus(uint32_t stat)
{
    return L(stat + G_FOCUS);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_focus_addr
// Description:  Address of the focus field, for the keyboard link.
// Parameter:    uint32_t stat                    device static storage
// Return:       uint32_t                         address
//-------------------------------------------------------------------------------------------------
uint32_t gs_focus_addr(uint32_t stat)
{
    return stat + G_FOCUS;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_fkeys
// Description:  Store the default function key table of the keyboard driver and tell it where a
//               bitmap block keeps its own table.
// Parameter:    uint32_t stat                    device static storage
//               uint32_t table                   default table
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_fkeys(uint32_t stat, uint32_t table)
{
    L(stat + G_FKDEF) = table;
    L(stat + G_FKOFS) = B_FKEYS;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_display_key
// Description:  Display shut-off on a key (spec 9, step 2): a key while the display is off
//               switches it on again and is dropped in focus mode; every key restarts the
//               counter.
// Parameter:    uint32_t stat                    device static storage
// Return:       int32_t                          1 if the key is dropped, else 0
//-------------------------------------------------------------------------------------------------
int32_t gs_display_key(uint32_t stat)
{
    int32_t drop;

    drop = 0;
    if (W(stat + G_SHUTCNT) == 0 && W(stat + G_SHUTTIME) != 0 && B(stat + G_FON) != 0) {
        drop = 1;
    }
    W(stat + G_SHUTCNT) = W(stat + G_SHUTTIME);
    return drop;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_irq_sr
// Description:  SR value that masks the interrupts of the device.
// Parameter:    uint32_t stat                    device static storage
// Return:       uint32_t                         SR value
//-------------------------------------------------------------------------------------------------
uint32_t gs_irq_sr(uint32_t stat)
{
    return W(stat + G_IRQSR);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_aux_mode
// Description:  Tell whether all keys go to the auxiliary buffer.
// Parameter:    uint32_t stat                    device static storage
// Return:       uint32_t                         non-zero in auxiliary mode
//-------------------------------------------------------------------------------------------------
uint32_t gs_aux_mode(uint32_t stat)
{
    return W(stat + G_AXMODE);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_aux_mode
// Description:  Set the auxiliary mode; a registered auxiliary signal is dropped.
// Parameter:    uint32_t stat                    device static storage
//               uint32_t mode                    non-zero = auxiliary mode
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_aux_mode(uint32_t stat, uint32_t mode)
{
    W(stat + G_AXSPRC) = 0;
    W(stat + G_AXMODE) = (uint16_t)mode;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_aux_count
// Description:  Characters in the auxiliary buffer.
// Parameter:    uint32_t stat                    device static storage
// Return:       uint32_t                         count
//-------------------------------------------------------------------------------------------------
uint32_t gs_aux_count(uint32_t stat)
{
    return W(stat + G_AXCNT);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_aux_get
// Description:  Take the next character of the auxiliary buffer. The caller has checked the
//               count and masks the device interrupts.
// Parameter:    uint32_t stat                    device static storage
// Return:       uint32_t                         character
//-------------------------------------------------------------------------------------------------
uint32_t gs_aux_get(uint32_t stat)
{
    uint32_t p;
    uint32_t ch;

    p = L(stat + G_AXOUT);
    ch = B(p);
    p = p + 1;
    if (p >= L(stat + G_AXEND)) {
        p = stat + G_AXBUF;
    }
    L(stat + G_AXOUT) = p;
    W(stat + G_AXCNT) = (uint16_t)(W(stat + G_AXCNT) - 1);
    return ch;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_aux_put
// Description:  Store a key in the auxiliary buffer.
// Parameter:    uint32_t stat                    device static storage
//               uint32_t ch                      key
// Return:       int32_t                          1 if stored, 0 if the buffer is full
//-------------------------------------------------------------------------------------------------
int32_t gs_aux_put(uint32_t stat, uint32_t ch)
{
    uint32_t p;

    if (W(stat + G_AXCNT) >= G_AXSIZE) {
        return 0;
    }
    p = L(stat + G_AXIN);
    B(p) = (uint8_t)ch;
    p = p + 1;
    if (p >= L(stat + G_AXEND)) {
        p = stat + G_AXBUF;
    }
    L(stat + G_AXIN) = p;
    W(stat + G_AXCNT) = (uint16_t)(W(stat + G_AXCNT) + 1);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_take_aux_sig
// Description:  Take the process registered for an auxiliary signal (once).
// Parameter:    uint32_t stat                    device static storage
//               uint32_t *sig                    receives its signal code
// Return:       uint32_t                         process id, 0 = none
//-------------------------------------------------------------------------------------------------
uint32_t gs_take_aux_sig(uint32_t stat, uint32_t *sig)
{
    uint32_t pid;

    pid = W(stat + G_AXSPRC);
    if (pid != 0) {
        *sig = W(stat + G_AXSIG);
        W(stat + G_AXSPRC) = 0;
    }
    return pid;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_aux_sig
// Description:  Register a process for a signal on auxiliary input.
// Parameter:    uint32_t stat                    device static storage
//               uint32_t pid                     process id
//               uint32_t sig                     signal code
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_aux_sig(uint32_t stat, uint32_t pid, uint32_t sig)
{
    W(stat + G_AXSIG) = (uint16_t)sig;
    W(stat + G_AXSPRC) = (uint16_t)pid;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_bm_name
// Description:  Name of a bitmap (NUL-terminated).
// Parameter:    uint32_t bm                      bitmap block
// Return:       uint32_t                         address of the name
//-------------------------------------------------------------------------------------------------
uint32_t gs_bm_name(uint32_t bm)
{
    return bm + B_DESC + BD_NAME;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_bm_cols
// Description:  Width of a bitmap.
// Parameter:    uint32_t bm                      bitmap block
// Return:       uint32_t                         columns in pixels
//-------------------------------------------------------------------------------------------------
uint32_t gs_bm_cols(uint32_t bm)
{
    return W(bm + B_DESC + BD_COLS);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_bm_rows
// Description:  Height of a bitmap.
// Parameter:    uint32_t bm                      bitmap block
// Return:       uint32_t                         rows in pixels
//-------------------------------------------------------------------------------------------------
uint32_t gs_bm_rows(uint32_t bm)
{
    return W(bm + B_DESC + BD_ROWS);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_bm_bpp
// Description:  Depth of a bitmap.
// Parameter:    uint32_t bm                      bitmap block
// Return:       uint32_t                         bits per pixel
//-------------------------------------------------------------------------------------------------
uint32_t gs_bm_bpp(uint32_t bm)
{
    return W(bm + B_DESC + BD_BPP);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_bm_attr
// Description:  Attributes of a bitmap.
// Parameter:    uint32_t bm                      bitmap block
// Return:       uint32_t                         attribute word
//-------------------------------------------------------------------------------------------------
uint32_t gs_bm_attr(uint32_t bm)
{
    return W(bm + B_DESC + BD_ATTR);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_bm_attr
// Description:  Set the attributes of a bitmap.
// Parameter:    uint32_t bm                      bitmap block
//               uint32_t attr                    attribute word
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_bm_attr(uint32_t bm, uint32_t attr)
{
    W(bm + B_DESC + BD_ATTR) = (uint16_t)attr;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_bm_owner
// Description:  Owner of a bitmap.
// Parameter:    uint32_t bm                      bitmap block
// Return:       uint32_t                         owner word (group byte, user byte)
//-------------------------------------------------------------------------------------------------
uint32_t gs_bm_owner(uint32_t bm)
{
    return W(bm + B_DESC + BD_OWNER);
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_set_bm_owner
// Description:  Set the owner of a bitmap.
// Parameter:    uint32_t bm                      bitmap block
//               uint32_t owner                   owner word (group byte, user byte)
// Return:       -
//-------------------------------------------------------------------------------------------------
void gs_set_bm_owner(uint32_t bm, uint32_t owner)
{
    W(bm + B_DESC + BD_OWNER) = (uint16_t)owner;
}

//-------------------------------------------------------------------------------------------------
// Function:     gs_bm_date
// Description:  Creation date and time of a bitmap.
// Parameter:    uint32_t bm                      bitmap block
// Return:       uint32_t                         address of yy mm dd hh mm ss
//-------------------------------------------------------------------------------------------------
uint32_t gs_bm_date(uint32_t bm)
{
    return bm + B_DESC + BD_DATE;
}
