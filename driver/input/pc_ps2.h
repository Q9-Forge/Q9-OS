#ifndef Q9_PC_PS2_H
#define Q9_PC_PS2_H
#include "port_io.h"
#include "../../include/q9keys.h"
#include "../video/winman/window.h"

/* PC keyboards use translated set 1 on the first i8042 port. */
struct q9_ps2_keyboard {
    unsigned key_tail;
    uint8_t shift, ctrl, alt, caps, caps_down, num, num_down, extended, pause;
};

static inline unsigned q9_ps2_decode(struct q9_ps2_keyboard *s, uint8_t byte, int window_keys)
{
    static const char plain[] =
        "\0\0331234567890-=\b\tqwertyuiop[]\r\0asdfghjkl;'\x60\0\\zxcvbnm,./\0*\0 ";
    static const char shifted[] =
        "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\r\0ASDFGHJKL:\"\x7e\0|ZXCVBNM<>?\0*\0 ";
    _Static_assert(sizeof(plain) == 59 && sizeof(shifted) == 59, "set-1 tables");
    if (s->pause) {
        --s->pause;
        return 0;
    }
    if (byte == 0xe1) {
        s->pause = 5;
        return 0;
    }
    if (byte == 0xe0) {
        s->extended = 1;
        return 0;
    }
    unsigned extended = s->extended;
    s->extended = 0;
    unsigned key = byte & 0x7f, up = byte & 0x80;
    if (key == 0x1d) {
        unsigned bit = 1U << extended;
        s->ctrl = up ? s->ctrl & ~bit : s->ctrl | bit;
    } else if (key == 0x38) {
        unsigned bit = 1U << extended;
        s->alt = up ? s->alt & ~bit : s->alt | bit;
    } else if (!up && window_keys && s->alt) {
        if (key >= 0x3b && key <= 0x3e) return WM_FIRST + key - 0x3b;
        switch (key) {
        case 0x48: return WM_UP;
        case 0x50: return WM_DOWN;
        case 0x4d: return WM_RIGHT;
        case 0x4b: return WM_LEFT;
        case 0x0f: return s->shift ? WM_PREVIOUS : WM_NEXT;
        case 0x1c: return WM_MAX;
        case 0x1f: return WM_CASCADE;
        case 0x22: return WM_GRID;
        case 0x32: return WM_MOSAIC;
        case 0x23: return WM_HORIZONTAL;
        case 0x2f: return WM_VERTICAL;
        case 0x14: return WM_TEXT;
        case 0x05: return WM_40;
        case 0x09: return WM_80;
        case 0x02: return WM_NATIVE;
        }
    } else if (extended) {
        if (!up && window_keys && s->ctrl && key == 0x4d) return WM_NEXT;
        if (!up && window_keys && s->ctrl && key == 0x4b) return WM_PREVIOUS;
        if (!up && key == 0x1c) return '\r';
        if (!up && key == 0x35) return '/';
    } else if (key == 0x45) {
        if (!up && !s->num_down) s->num ^= 1;
        s->num_down = !up;
    } else if (!up && window_keys && key >= 0x3b && key <= 0x44) {
        return WM_F1 + key - 0x3b;
    } else if (key == 0x2a || key == 0x36) {
        unsigned bit = key == 0x2a ? 1 : 2;
        s->shift = up ? s->shift & ~bit : s->shift | bit;
    } else if (key == 0x3a) {
        if (!up && !s->caps_down) s->caps ^= 1;
        s->caps_down = !up;
    } else if (!up && key < sizeof(plain) - 1) {
        uint8_t c = plain[key];
        unsigned upper = s->shift != 0;
        if (c >= 'a' && c <= 'z') {
            if (s->ctrl) return c & 31;
            upper ^= s->caps;
        }
        return upper ? shifted[key] : c;
    }
    if (!up && key >= 0x47 && key <= 0x53) {
        static const unsigned char keypad[] = {95,96,97,86,92,93,94,87,89,90,91,98,99};
        unsigned bytes = q9_keyboard_bytes(keypad[key-0x47], !extended && (s->num ^ !!s->shift));
        s->key_tail = bytes >> 8;
        return bytes & 255;
    }
    return 0;
}

static inline int q9_ps2_read(struct q9_ps2_keyboard *s, int window_keys)
{
    if (s->key_tail) {
        int ch = s->key_tail & 255;
        s->key_tail >>= 8;
        return ch;
    }
    for (unsigned n = 0; n < 16; ++n) {
        uint8_t status = inb(0x64);
        if ((status & 0x21) != 1) break;
        uint8_t byte = inb(0x60);
        if (!(status & 0xc0)) {
            unsigned key = q9_ps2_decode(s, byte, window_keys);
            if (key) return key;
        }
    }
    return -1;
}

#endif
