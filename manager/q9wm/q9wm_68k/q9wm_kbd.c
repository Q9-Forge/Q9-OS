//-------------------------------------------------------------------------------------------------
// File:         q9wm_kbd.c
//
// Description:  Keyboard and focus of the window file manager q9wm: attaching the keyboard
//               device (QSS_SetKey), the keyboard input that runs in the context of the reader
//               program (QSS_KbdRun), routing of keys to the focus window or the console, the
//               auxiliary keyboard and console output. Behaviour: docs/spec.md, sections 5, 7 - 10.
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
//
// The keyboard device is used only through its system path and public I/O calls; its driver is
// never called directly.

#include "q9wm.h"

#define KEY_LEN             1           // one key per read

//-------------------------------------------------------------------------------------------------
// Function:     path_call
// Description:  GetStat or SetStat on a system path.
// Parameter:    uint32_t path                    system path number
//               uint32_t code                    status code
//               uint32_t d2                      value for D2
//               uint32_t a0                      value for A0
//               int32_t set                      1 = SetStat, 0 = GetStat
//               uint32_t *d0                     receives D0 after the call (may be 0)
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
static int32_t path_call(uint32_t path, uint32_t code, uint32_t d2, uint32_t a0, int32_t set,
                         uint32_t *d0)
{
    uint32_t r[K_REGS];
    int32_t e;

    r[K_D0] = path;
    r[K_D1] = code;
    r[K_D2] = d2;
    r[K_D3] = 0;
    r[K_A0] = a0;
    if (set != 0) {
        e = q9wm_k_setstt(r);
    } else {
        e = q9wm_k_getstt(r);
    }
    if (e == 0 && d0 != 0) {
        *d0 = r[K_D0];
    }
    return e;
}

//-------------------------------------------------------------------------------------------------
// Function:     route_key
// Description:  Steps 4 - 7 of the keyboard input (spec 9): switch character, focus, special
//               characters, input buffer, signals and wake-up of the reader.
// Parameter:    uint32_t stat                    device static storage
//               uint32_t ch                      key
// Return:       -
//-------------------------------------------------------------------------------------------------
static void route_key(uint32_t stat, uint32_t ch)
{
    uint32_t t;
    uint32_t kind;
    uint32_t pid;
    uint32_t sig;

    if (gs_focus_fixed(stat) == 0 && ch == gs_switch(stat)) {
        gs_toggle_focus(stat);
        return;
    }
    t = stat;
    if (gs_focus_on(stat) != 0) {
        t = gs_focus(stat);
        if (t == 0) {
            return;
        }
    }
    if (ch != 0) {
        kind = gs_special(t, ch);
        if (kind == PD_INT) {
            wm_send(gs_owner(t), Q9_SIG_INTRPT);
        } else if (kind == PD_QUT) {
            wm_send(gs_owner(t), Q9_SIG_ABORT);
        } else if (kind == PD_PSC) {
            gs_set_pause(t, ch);
        } else if (kind == PD_XON) {
            gs_set_xoff(t, 0);
            wm_send(gs_take_wake(t), Q9_SIG_WAKE);
            return;
        } else if (kind == PD_XOFF) {
            gs_set_xoff(t, 1);
            return;
        }
    }
    gs_input_put(t, ch);
    sig = 0;
    pid = gs_take_ssig(t, &sig);
    wm_send(pid, sig);
    wm_send(gs_take_wake(t), Q9_SIG_WAKE);
}

//-------------------------------------------------------------------------------------------------
// Function:     handle_key
// Description:  One key from the keyboard device (spec 9, steps 2 - 7).
// Parameter:    uint32_t stat                    device static storage
//               uint32_t ch                      key
// Return:       -
//-------------------------------------------------------------------------------------------------
static void handle_key(uint32_t stat, uint32_t ch)
{
    uint32_t pid;
    uint32_t sig;

    if (gs_display_key(stat) != 0) {
        return;
    }
    if (gs_aux_mode(stat) != 0) {
        gs_aux_put(stat, ch);
        sig = 0;
        pid = gs_take_aux_sig(stat, &sig);
        wm_send(pid, sig);
        return;
    }
    route_key(stat, ch);
}

//-------------------------------------------------------------------------------------------------
// Function:     wake_reader
// Description:  Wake the keyboard reader, so that it sees a new or detached keyboard device.
// Parameter:    uint32_t stat                    device static storage
// Return:       -
//-------------------------------------------------------------------------------------------------
static void wake_reader(uint32_t stat)
{
    uint32_t rd;

    rd = gs_reader(stat);
    if (rd != 0) {
        wm_send(W(rd + P_ID), Q9_SIG_WAKE);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     kbd_setkey
// Description:  SetStat QSS_SetKey: attach a keyboard device (spec 8.2); cA0 = 0 only detaches.
// Parameter:    struct wm_ctx *c                 call context (cA0 = device name or 0, cD2 =
//                                                switch character, cD3 = focus mode)
//               uint32_t stat                    device static storage
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
int32_t kbd_setkey(struct wm_ctx *c, uint32_t stat)
{
    uint32_t path;
    uint32_t table;
    uint32_t opt;
    uint32_t r[K_REGS];
    int16_t mode;
    int32_t e;

    gs_set_switch(stat, W(c->regs + R_D2 + R_LOW_WORD));
    mode = (int16_t)W(c->regs + R_D3 + R_LOW_WORD);
    if (mode < 0) {
        gs_set_focus_mode(stat, GS_FOCUS_FIXED);
    } else if (mode == 0) {
        gs_set_focus_mode(stat, GS_FOCUS_OFF);
    } else {
        gs_set_focus_mode(stat, GS_FOCUS_ON);
    }

    path = gs_kbd_path(stat);
    if (path != GS_NOPATH) {
        gs_set_kbd_path(stat, GS_NOPATH);
        r[K_D0] = path;
        q9wm_k_close(r);
    }
    if (L(c->regs + R_A0) == 0) {
        wake_reader(stat);
        return 0;
    }

    r[K_D0] = MODE_UPDATE;
    r[K_A0] = L(c->regs + R_A0);
    e = q9wm_k_open(r);
    if (e != 0) {
        return e;
    }
    path = r[K_D0] & 0xFFFF;

    // The option block is not put on the system stack: the calls below already nest a second
    // I/O call into this one.
    r[K_D0] = OPT_BLOCK;
    e = q9wm_k_srqmem(r);
    if (e == 0) {
        opt = r[K_A2];
        e = path_call(path, SS_OPT, 0, opt, 0, 0);
        if (e == 0) {
            B(opt + OPT_UPC) = 0;
            B(opt + OPT_EKO) = 0;
            B(opt + OPT_ALF) = 0;
            B(opt + OPT_NUL) = 0;
            B(opt + OPT_PAU) = 0;
            B(opt + OPT_PSC) = 0;
            B(opt + OPT_INT) = 0;
            B(opt + OPT_QUT) = 0;
            B(opt + OPT_XON) = 0;
            B(opt + OPT_XOFF) = 0;
            e = path_call(path, SS_OPT, 0, opt, 1, 0);
        }
        r[K_D0] = OPT_BLOCK;
        r[K_A2] = opt;
        q9wm_k_srtmem(r);
    }
    if (e != 0) {
        r[K_D0] = path;
        q9wm_k_close(r);
        return e;
    }
    gs_set_kbd_path(stat, path);

    table = 0;
    if (path_call(path, SS_KBDLNK, gs_focus_addr(stat), 0, 1, &table) == 0) {
        gs_set_fkeys(stat, table);
    }
    wake_reader(stat);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     kbd_run
// Description:  SetStat QSS_KbdRun: the keyboard input in the context of the caller (spec 10).
//               Returns when the keyboard device is detached or a signal arrives.
// Parameter:    struct wm_ctx *c                 call context
//               uint32_t stat                    device static storage
// Return:       int32_t                          0 after detaching, the signal code, or an error
//-------------------------------------------------------------------------------------------------
int32_t kbd_run(struct wm_ctx *c, uint32_t stat)
{
    uint32_t path;
    uint32_t r[K_REGS];
    uint8_t key;
    int32_t e;
    int32_t sig;

    if (gs_reader(stat) != 0) {
        return Q9_ERR_DEVBSY;
    }
    gs_set_reader(stat, c->proc);
    for (;;) {
        path = gs_kbd_path(stat);
        if (path == GS_NOPATH) {
            e = 0;
            break;
        }
        e = path_call(path, SS_READY, 0, 0, 0, 0);
        if (e == 0) {
            r[K_D0] = path;
            r[K_D1] = KEY_LEN;
            r[K_A0] = (uint32_t)&key;
            e = q9wm_k_read(r);
            if (e != 0) {
                break;
            }
            handle_key(stat, key);
            continue;
        }
        if (e != Q9_ERR_NOTRDY) {
            break;
        }
        e = path_call(path, SS_SSIG, Q9_SIG_WAKE, 0, 1, 0);
        if (e != 0) {
            break;
        }
        sig = wm_sleep(c);
        if (sig != 0) {
            e = sig;
            break;
        }
    }
    path = gs_kbd_path(stat);
    if (path != GS_NOPATH) {
        path_call(path, SS_RELEA, 0, 0, 1, 0);
    }
    gs_set_reader(stat, 0);
    return e;
}

//-------------------------------------------------------------------------------------------------
// Function:     kbd_aux
// Description:  GetStat QSS_AuxKbd .. QSS_AuxPut (spec 7).
// Parameter:    struct wm_ctx *c                 call context
//               uint32_t stat                    device static storage
//               uint32_t code                    status code
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
int32_t kbd_aux(struct wm_ctx *c, uint32_t stat, uint32_t code)
{
    uint32_t pid;
    uint32_t sig;
    uint32_t sr;
    uint32_t n;
    int32_t s;

    pid = W(c->proc + P_ID);
    if (code == SS_AUXKBD) {
        gs_set_aux_mode(stat, W(c->regs + R_D2 + R_LOW_WORD));
        return 0;
    }
    if (code == SS_AUXREAD) {
        for (;;) {
            sr = q9wm_irq_mask(gs_irq_sr(stat));
            if (gs_aux_count(stat) != 0) {
                L(c->regs + R_D0) = gs_aux_get(stat);
                q9wm_irq_restore(sr);
                return 0;
            }
            gs_set_aux_sig(stat, pid, Q9_SIG_WAKE);
            q9wm_irq_restore(sr);
            s = wm_sleep(c);
            if (s != 0) {
                return s;
            }
        }
    }
    if (code == SS_AUXRDY) {
        n = gs_aux_count(stat);
        L(c->regs + R_D0) = n;
        if (n == 0) {
            return Q9_ERR_NOTRDY;
        }
        return 0;
    }
    if (code == SS_AUXSSIG) {
        sig = W(c->regs + R_D2 + R_LOW_WORD);
        sr = q9wm_irq_mask(gs_irq_sr(stat));
        if (gs_aux_count(stat) == 0) {
            gs_set_aux_sig(stat, pid, sig);
            q9wm_irq_restore(sr);
            return 0;
        }
        q9wm_irq_restore(sr);
        wm_send(pid, sig);
        return 0;
    }
    route_key(stat, B(c->regs + R_D2 + R_LOW_BYTE));
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     kbd_conout
// Description:  Output of the console path: one character to the keyboard device; waits while
//               X-OFF is set (spec 5). Without a keyboard device the character is dropped.
// Parameter:    struct wm_ctx *c                 call context
//               uint32_t stat                    device static storage
//               uint32_t ch                      character
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
int32_t kbd_conout(struct wm_ctx *c, uint32_t stat, uint32_t ch)
{
    uint32_t path;
    uint32_t r[K_REGS];
    uint8_t out;
    int32_t sig;

    for (;;) {
        path = gs_kbd_path(stat);
        if (path == GS_NOPATH) {
            return 0;
        }
        if (gs_xoff(stat) == 0) {
            break;
        }
        gs_set_wake(stat, W(c->proc + P_ID));
        sig = wm_sleep(c);
        if (sig != 0) {
            return sig;
        }
    }
    out = (uint8_t)ch;
    r[K_D0] = path;
    r[K_D1] = KEY_LEN;
    r[K_A0] = (uint32_t)&out;
    return q9wm_k_write(r);
}
