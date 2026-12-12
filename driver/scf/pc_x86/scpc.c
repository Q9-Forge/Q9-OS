// VGA mode 3 and translated set-1 keyboard, including firmware USB legacy input.
#include "q9scfdrv.h"

enum { COLS = 80, ROWS = 25, CELLS = COLS * ROWS };
typedef struct {
    Q9_ScfDrvDispatch dispatch;
    unsigned pos;
    uint8_t shift, ctrl, caps, caps_down, extended, pause, pending, wrap, after_cr;
} Console;
_Static_assert(sizeof(Console) <= 64, "increase SCF driver statics");

static uint8_t input(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1,%0" : "=a"(value) : "Nd"(port));
    return value;
}

static void output(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0,%1" :: "a"(value), "Nd"(port));
}

static void cursor(unsigned pos)
{
    output(0x3d4, 14);
    output(0x3d5, pos >> 8);
    output(0x3d4, 15);
    output(0x3d5, pos);
}

static void clear_from(unsigned offset)
{
    volatile uint16_t *screen = (volatile uint16_t *)0xb8000;
    while (offset < CELLS)
        screen[offset++] = 0x0720;
}

uint32_t pc_init(void *globals, Q9_DevList *dev)
{
    Console *s = globals;
    (void)dev;
    s->pos = s->after_cr = s->wrap = s->pending = s->extended = s->pause = 0;
    s->shift = s->ctrl = s->caps = s->caps_down = 0;
    clear_from(0);
    cursor(0);
    return 0;
}

uint32_t pc_term(void *globals, Q9_DevList *dev)
{
    (void)globals;
    (void)dev;
    return 0;
}

static void advance(Console *s)
{
    volatile uint16_t *screen = (volatile uint16_t *)0xb8000;
    if (s->pos >= CELLS) {
        for (unsigned i = 0; i < CELLS - COLS; ++i)
            screen[i] = screen[i + COLS];
        clear_from(CELLS - COLS);
        s->pos -= COLS;
    }
}

uint32_t pc_write(void *globals, Q9_DevList *dev, uint8_t ch)
{
    Console *s = globals;
    volatile uint16_t *screen = (volatile uint16_t *)0xb8000;
    (void)dev;
    // Raw Q9 records end in CR. Cooked SCF output may append LF.
    unsigned paired = s->after_cr && ch == '\n';
    s->after_cr = ch == '\r';
    if (paired)
        return 0;
    if (ch == '\r' || ch == '\n') {
        s->pos += COLS - s->pos % COLS;
        advance(s);
    } else if (ch == '\b') {
        if (!s->wrap && s->pos)
            --s->pos;
    } else if (ch == '\f') {
        clear_from(0);
        s->pos = 0;
    } else if (ch >= ' ' || ch == '\t') {
        // Defer wrapping until another printable character arrives. An
        // 80-column line followed by SCF's CR/LF advances only one row.
        if (s->wrap) {
            ++s->pos;
            advance(s);
        }
        unsigned n = ch == '\t' ? 8 - s->pos % 8 : 1;
        while (n--) {
            screen[s->pos] = 0x0700 | (ch == '\t' ? ' ' : ch);
            s->wrap = s->pos % COLS == COLS - 1;
            if (!s->wrap)
                ++s->pos;
        }
        cursor(s->pos);
        return 0;
    } else {
        return 0;
    }
    s->wrap = 0;
    cursor(s->pos);
    return 0;
}

static uint8_t decode(Console *s, uint8_t byte)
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
    } else if (extended) {
        if (!up && key == 0x1c) return '\r';
        if (!up && key == 0x35) return '/';
        if (!up && key == 0x53) return '\b';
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
    return 0;
}

// SCF sleeps between polls. Preserve the first decoded byte across SS.Ready.
int32_t pc_ready(void *globals, Q9_DevList *dev)
{
    Console *s = globals;
    (void)dev;
    for (unsigned n = 0; !s->pending && n < 16; ++n) {
        uint8_t status = input(0x64);
        if ((status & 0x21) != 1)
            break;
        uint8_t byte = input(0x60);
        if (!(status & 0xc0))
            s->pending = decode(s, byte);
    }
    return s->pending != 0;
}

int32_t pc_read(void *globals, Q9_DevList *dev)
{
    Console *s = globals;
    if (!pc_ready(s, dev)) return Q9_SCFDRV_AGAIN;
    int32_t ch = s->pending;
    s->pending = 0;
    return ch;
}
