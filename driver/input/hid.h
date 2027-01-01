/* Shared boot HID input state, independent of the controller transport. */
#ifndef Q9_HID_INPUT_H
#define Q9_HID_INPUT_H

#include <stddef.h>
#include <stdint.h>
#include "../../include/q9keymap.h"

#define Q9_HID_KEY_QUEUE 256

struct q9_hid_keyboard {
    uint8_t previous[8], repeat_key, modifiers, locks;
    uint32_t repeat_at;
};

struct q9_hid_mouse {
    struct q9_hid_mouse *next;
    uint8_t buttons;
};

struct q9_hid_input {
    struct q9_hid_mouse *mice;
    unsigned window_keys;
    uint16_t queue[Q9_HID_KEY_QUEUE];
    unsigned head, tail, dropped;
    uint64_t motion[32];
    unsigned motion_in, motion_out;
    struct q9_keymap keymap;
    unsigned keymap_loaded;
};

void q9_hid_keyboard_report(struct q9_hid_input *, struct q9_hid_keyboard *,
                            const uint8_t report[8], uint32_t now);
void q9_hid_keyboard_repeat(struct q9_hid_input *, struct q9_hid_keyboard *, uint32_t now);
int q9_hid_getchar(struct q9_hid_input *);
int q9_hid_keymap_set(struct q9_hid_input *, const struct q9_keymap *, size_t);
int q9_hid_keymap_name(const struct q9_hid_input *, char *, size_t);

/* Keep each mouse instance alive from attach through detach. The transport
 * serializes these operations with report delivery and console event reads. */
void q9_hid_mouse_attach(struct q9_hid_input *, struct q9_hid_mouse *);
void q9_hid_mouse_detach(struct q9_hid_input *, struct q9_hid_mouse *);
void q9_hid_mouse_report(struct q9_hid_input *, struct q9_hid_mouse *,
                         uint8_t buttons, uint8_t dx, uint8_t dy, uint8_t wheel);
/* -1 empty, 0 disconnected, otherwise bit 32 plus buttons, dx, dy, wheel. */
int64_t q9_hid_mouse_event(struct q9_hid_input *);

#endif
