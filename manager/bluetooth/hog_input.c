#include "hog_input.h"

int q9_hog_handles_valid(const struct q9_hog_characteristics *handles)
{
    return handles && handles->protocol_mode && handles->keyboard_value != handles->mouse_value &&
        !!handles->keyboard_value == !!handles->keyboard_cccd &&
        !!handles->mouse_value == !!handles->mouse_cccd;
}

int q9_hog_configure(struct q9_hog_peer *peer, struct q9_hid_input *input, uint32_t session,
                     const struct q9_hog_characteristics *handles, q9_hog_write write,
                     void *host)
{
    const uint8_t boot_mode = 0;
    const uint8_t notifications[] = {1, 0};
    if (!q9_hog_handles_valid(handles) || !write || !session || !input || peer->input) return -1;

    if (write(host, session, handles->protocol_mode, &boot_mode, sizeof(boot_mode), 0)) return -1;
    if (handles->keyboard_cccd &&
        write(host, session, handles->keyboard_cccd, notifications, sizeof(notifications), 1)) return -1;
    if (handles->mouse_cccd &&
        write(host, session, handles->mouse_cccd, notifications, sizeof(notifications), 1)) return -1;
    return q9_hog_open(peer, input, session, handles->keyboard_value, handles->mouse_value);
}

int q9_hog_open(struct q9_hog_peer *peer, struct q9_hid_input *input, uint32_t session,
                uint16_t keyboard_value, uint16_t mouse_value)
{
    if (!input || !session || peer->input || keyboard_value == mouse_value) return -1;
    *peer = (struct q9_hog_peer){
        .input = input,
        .session = session,
        .keyboard_value = keyboard_value,
        .mouse_value = mouse_value
    };
    if (mouse_value) q9_hid_mouse_attach(input, &peer->mouse);
    return 0;
}

void q9_hog_close(struct q9_hog_peer *peer, uint32_t session)
{
    if (!peer->input || session != peer->session) return;
    if (peer->mouse_value) q9_hid_mouse_detach(peer->input, &peer->mouse);
    *peer = (struct q9_hog_peer){0};
}

int q9_hog_notify(struct q9_hog_peer *peer, uint32_t session, uint16_t value,
                  const uint8_t *report, size_t length, uint32_t now)
{
    if (!peer->input || session != peer->session || !value) return 0;
    if (value == peer->keyboard_value) {
        if (!report || length != Q9_HOG_KEYBOARD_REPORT_BYTES) return -1;
        q9_hid_keyboard_report(peer->input, &peer->keyboard, report, now);
    } else if (value == peer->mouse_value) {
        if (!report || length != Q9_HOG_MOUSE_REPORT_BYTES) return -1;
        q9_hid_mouse_report(peer->input, &peer->mouse, report[0], report[1], report[2], 0);
    } else {
        return 0;
    }
    return 1;
}

void q9_hog_repeat(struct q9_hog_peer *peer, uint32_t now)
{
    if (peer->input && peer->keyboard_value)
        q9_hid_keyboard_repeat(peer->input, &peer->keyboard, now);
}
