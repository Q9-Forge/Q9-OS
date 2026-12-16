//-------------------------------------------------------------------------------------------------
// File:         q9wm_kbd.c
//
// Description:  Keyboard and focus of the window file manager q9wm: attaching the keyboard
//               path of q9kbd (QSS_KbdPath), the keys q9kbd reads in user state (QSS_KeyIn),
//               routing of keys to the focus window or the console, the auxiliary keyboard and
//               console output. Behaviour: docs/spec.md, sections 5, 7 - 10.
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
// 26-12-17| 0.11| q9kbd opens and reads the keyboard in user state: QSS_KbdPath (Q$Dup of  | cla
//         |     | its path), QSS_KeyIn; QSS_SetKey only detaches; QSS_KbdRun removed       |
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
// Function:     reader_alive
// Description:  Tell whether the registered keyboard reader still runs and still holds the
//               keyboard path (a reader that ended without detaching leaves its entry behind).
// Parameter:    uint32_t stat                    device static storage
// Return:       int32_t                          1 if it runs, else 0
//-------------------------------------------------------------------------------------------------
static int32_t reader_alive(uint32_t stat)
{
    uint32_t rd;
    uint32_t r[K_REGS];

    rd = gs_reader(stat);
    if (rd == 0) {
        return 0;
    }
    r[K_D0] = W(rd + P_ID);
    if (q9wm_k_gprocp(r) != 0 || r[K_A1] != rd) {
        return 0;
    }
    return wm_has_path(rd, gs_kbd_path(stat));
}

//-------------------------------------------------------------------------------------------------
// Function:     detach
// Description:  Detach the keyboard: close the path of q9wm (Q$Dup in kbd_path) and forget the
//               reader. A running reader gets QS$Abort and ends (spec 10).
// Parameter:    uint32_t stat                    device static storage
//               int32_t notify                   1 = signal the reader if it runs
// Return:       -
//-------------------------------------------------------------------------------------------------
static void detach(uint32_t stat, int32_t notify)
{
    uint32_t path;
    uint32_t rd;
    uint32_t r[K_REGS];

    rd = 0;
    if (notify != 0 && reader_alive(stat) != 0) {
        rd = W(gs_reader(stat) + P_ID);
    }
    path = gs_kbd_path(stat);
    gs_set_kbd_path(stat, GS_NOPATH);
    gs_set_reader(stat, 0);
    if (path != GS_NOPATH) {
        r[K_D0] = path;
        q9wm_k_close(r);
    }
    if (rd != 0) {
        wm_send(rd, Q9_SIG_ABORT);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     kbd_setkey
// Description:  SetStat QSS_SetKey (spec 8.2). With cA0 = 0 it detaches the keyboard (the reader
//               gets QS$Abort unless it is the caller). A device
//               name is refused: q9wm opens no device inside a manager call (a nested Q$Open
//               overruns the system stack of the caller); q9kbd opens the keyboard in user
//               state and hands its path over with QSS_KbdPath.
// Parameter:    struct wm_ctx *c                 call context (cA0 = 0)
//               uint32_t stat                    device static storage
// Return:       int32_t                          0 or QErr$UnkSvc
//-------------------------------------------------------------------------------------------------
int32_t kbd_setkey(struct wm_ctx *c, uint32_t stat)
{
    if (L(c->regs + R_A0) != 0) {
        return Q9_ERR_UNKSVC;
    }
    detach(stat, gs_reader(stat) != c->proc);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     kbd_path
// Description:  SetStat QSS_KbdPath (spec 8.2): the caller (q9kbd) has opened the keyboard
//               device and set its path options; q9wm takes the system path of that path
//               (Q$Dup, so it stays open for the console output when the reader ends) and
//               registers the caller as the keyboard reader.
// Parameter:    struct wm_ctx *c                 call context (cA0 = path number of the caller,
//                                                cD2 = switch character, cD3 = focus mode)
//               uint32_t stat                    device static storage
// Return:       int32_t                          0 or error code
//-------------------------------------------------------------------------------------------------
int32_t kbd_path(struct wm_ctx *c, uint32_t stat)
{
    uint32_t n;
    uint32_t path;
    uint32_t table;
    uint32_t r[K_REGS];
    int16_t mode;
    int32_t e;

    n = L(c->regs + R_A0);
    if (n >= P_NPATHS) {
        return Q9_ERR_BPNUM;
    }
    path = W(c->proc + P_PATH + (n << 1)) & P_PATH_MASK;
    if (path == 0) {
        return Q9_ERR_BPNUM;
    }
    if (reader_alive(stat) != 0) {
        return Q9_ERR_DEVBSY;
    }
    detach(stat, 0);

    r[K_D0] = path;
    e = q9wm_k_dup(r);
    if (e != 0) {
        return e;
    }
    gs_set_switch(stat, W(c->regs + R_D2 + R_LOW_WORD));
    mode = (int16_t)W(c->regs + R_D3 + R_LOW_WORD);
    if (mode < 0) {
        gs_set_focus_mode(stat, GS_FOCUS_FIXED);
    } else if (mode == 0) {
        gs_set_focus_mode(stat, GS_FOCUS_OFF);
    } else {
        gs_set_focus_mode(stat, GS_FOCUS_ON);
    }
    gs_set_kbd_path(stat, path);
    gs_set_reader(stat, c->proc);

    table = 0;
    if (path_call(path, SS_KBDLNK, gs_focus_addr(stat), 0, 1, &table) == 0) {
        gs_set_fkeys(stat, table);
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     kbd_keyin
// Description:  SetStat QSS_KeyIn (spec 10): one key read by the keyboard reader in user state
//               goes through the keyboard input (spec 9).
// Parameter:    struct wm_ctx *c                 call context (cD2 = key in the low byte)
//               uint32_t stat                    device static storage
// Return:       int32_t                          0, or QErr$EOF if the caller is not the reader
//                                                (the keyboard was detached: q9kbd ends)
//-------------------------------------------------------------------------------------------------
int32_t kbd_keyin(struct wm_ctx *c, uint32_t stat)
{
    if (gs_kbd_path(stat) == GS_NOPATH || gs_reader(stat) != c->proc) {
        return Q9_ERR_EOF;
    }
    handle_key(stat, B(c->regs + R_D2 + R_LOW_BYTE));
    return 0;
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
