/* Shared SCF/WinMan status and reader-owned close handling. */
/* The input reader owns a window. Output redirection and window utilities
 * must not take ownership away from a running game. Only signal the reader
 * itself when WINMAN reports a pending title-bar close. */
static int close_requested(unsigned unit)
{
    uint32_t id[Q9X_PB_MAXSIZE / 4] = {0};
    id[0] = Q9_SVC_ID | (Q9X_SVC_EDITION << 16);
    id[Q9X_PB_PARAMSIZE / 4] = sizeof(id);
    if (window_kcall(id)) return 0;
    struct q9a_session session = { .pid = id[Q9X_ID_PROCID / 4] };
    if (session.pid <= 1 || wm(Q9D_SESSION, (uintptr_t)&session, unit) ||
        session.signal != Q9A_S_QUIT) return 0;

    uint32_t send[Q9X_PB_MAXSIZE / 4] = {0};
    send[0] = Q9_SVC_SEND | (Q9X_SVC_EDITION << 16);
    send[Q9X_PB_PARAMSIZE / 4] = sizeof(send);
    send[Q9X_SEND_PROCID / 4] = session.pid;
    send[Q9X_SEND_SIGNAL / 4] = session.signal;
    return !window_kcall(send);
}

static uint32_t window_status(unsigned unit, uint16_t code, void *param)
{
    if (!param) return 225;
    if (code == Q9A_SS_WSIZE) {
        *(uint32_t *)param = wm(Q9D_GRID, 0, unit);
        return 0;
    }
    if (code == Q9A_SS_MOUSE) {
        poll_console();
        return wm(Q9D_MOUSE, (uintptr_t)param, sizeof(struct q9a_mouse_state));
    }
    if (code == Q9A_SS_CANVAS_MOUSE) {
        poll_console();
        return wm(Q9D_CANVAS_MOUSE, (uintptr_t)param, unit);
    }
    if (code == Q9A_SS_DISPLAY_INFO)
        return wm(Q9D_DISPLAY_INFO, (uintptr_t)param, sizeof(struct q9a_display_info)) ? 208 : 0;
    if (code == Q9A_SS_CANVAS_SIZE) {
        *(uint32_t *)param = wm(Q9D_CANVAS_SIZE, 0, unit);
        return 0;
    }
    if (code == Q9A_SS_CANVAS_TEXT) {
        *(uint32_t *)param = 1;
        return 0;
    }
    if (code == Q9A_SS_GPLIST)
        return wm(Q9D_GP_LIST, (uintptr_t)param, sizeof(struct q9a_gp_list));
    return 0xd0;
}
