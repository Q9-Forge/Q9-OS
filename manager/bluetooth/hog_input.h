/* Bluetooth LE HID boot input, called by the Bluetooth host service. */
#ifndef Q9_HOG_INPUT_H
#define Q9_HOG_INPUT_H

#include "../../driver/input/hid.h"

enum { Q9_HOG_KEYBOARD_REPORT_BYTES = 8, Q9_HOG_MOUSE_REPORT_BYTES = 3 };

struct q9_hog_peer {
    struct q9_hid_input *input;
    struct q9_hid_keyboard keyboard;
    struct q9_hid_mouse mouse;
    uint32_t session;
    uint16_t keyboard_value, mouse_value;
};

/* Value and Client Characteristic Configuration handles discovered by the
 * host for one HID service. A missing input characteristic has both zero. */
struct q9_hog_characteristics {
    uint16_t protocol_mode;
    uint16_t keyboard_value, keyboard_cccd;
    uint16_t mouse_value, mouse_cccd;
};

int q9_hog_handles_valid(const struct q9_hog_characteristics *);

typedef int (*q9_hog_write)(void *host, uint32_t session, uint16_t handle,
                            const uint8_t *value, size_t length, int with_response);

/* Called on the host service worker after authenticating the connection.
 * The write callback must wait for confirmation for a write with response.
 * On failure the caller disconnects the session before reusing the peer. */
int q9_hog_configure(struct q9_hog_peer *, struct q9_hid_input *, uint32_t session,
                     const struct q9_hog_characteristics *, q9_hog_write, void *host);

/* The host must call open only after verifying the peer's bond and link
 * security, selecting Boot Protocol, and enabling notifications. A session
 * identifies this connection lifetime, even if the controller reuses its
 * connection handle. A zero value handle means the report is unavailable.
 * Serialize access with the input consumer. Call close on loss of link or
 * encryption before releasing the peer object. */
int q9_hog_open(struct q9_hog_peer *, struct q9_hid_input *, uint32_t session,
                uint16_t keyboard_value, uint16_t mouse_value);
void q9_hog_close(struct q9_hog_peer *, uint32_t session);

/* Returns 1 for an accepted report, 0 for an unrelated notification, or
 * -1 for a malformed report on a subscribed characteristic. */
int q9_hog_notify(struct q9_hog_peer *, uint32_t session, uint16_t value,
                  const uint8_t *report, size_t length, uint32_t now);
void q9_hog_repeat(struct q9_hog_peer *, uint32_t now);

#endif
