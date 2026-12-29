/* ANSI control sequences and UTF-8 for text windows. Level 2 codes keep
 * working next to them. A graphics window reads Level 2 codes only, so the
 * drawing codes that share ESC D, ESC E and ESC M never compete with ANSI. */
#include "unicode.h"

enum { ANSI_CSI = 0x100, ANSI_STRING, ANSI_CHARSET }; /* prefixes above any byte */
enum { ANSI_MAX = 9999, TAB_STOP = 8, REPLACEMENT = '?' };
enum { C0_BS = 8, C0_LF = 10, C0_CR = 13, C0_CAN = 24, C0_SUB = 26, C0_ESC = 27 };

static int ansi_on(unsigned id)
{
    return windows[id].ansi && !windows[id].terminal && !surfaces[id].mode;
}
/* ANSI counts red, green, blue from the low bit. The window palette starts with blue. */
static unsigned ansi_color(unsigned n)
{
    return (n & 10) | ((n & 1) << 2) | ((n & 4) >> 2);
}
static unsigned nearest_color(unsigned r, unsigned g, unsigned b)
{
    unsigned best = 0, distance = ~0U;
    for (unsigned n = 0; n < 16; n++) {
        unsigned i = ansi_color(n); /* On a tie the lower ANSI number wins, as in lib/terminal. */
        int dr = (int)r - (int)(defaults[i] >> 16), dg = (int)g - (int)((defaults[i] >> 8) & 255);
        int db = (int)b - (int)(defaults[i] & 255);
        unsigned d = dr * dr + dg * dg + db * db;
        if (d < distance) {
            distance = d;
            best = i;
        }
    }
    return best;
}
static unsigned indexed_color(unsigned n)
{
    /* 16 named colors, a 6x6x6 cube and 24 shades of gray. */
    static const uint8_t levels[] = {0, 95, 135, 175, 215, 255};
    if (n < 16) return ansi_color(n);
    if (n >= 232) {
        unsigned gray = 8 + 10 * (n - 232);
        return nearest_color(gray, gray, gray);
    }
    n -= 16;
    return nearest_color(levels[n / 36], levels[n / 6 % 6], levels[n % 6]);
}
/* Remember the window colors when a program starts to change them. */
static void pen_begin(struct window *w)
{
    if (w->ansi_pen) return;
    w->ansi_pen = 1;
    w->base_fg = w->fg;
    w->base_bg = w->bg;
    w->base_style = w->style;
    w->base_reverse = w->reverse;
}
static void pen_reset(struct window *w)
{
    if (!w->ansi_pen) return;
    w->fg = w->base_fg;
    w->bg = w->base_bg;
    w->style = w->base_style;
    w->reverse = w->base_reverse;
    w->ansi_pen = w->dim = 0;
}
static void ansi_reset(struct window *w)
{
    pen_reset(w);
    w->pending = w->top = w->bottom = w->nowrap = w->charset = w->utf_need = w->utf_used = 0;
    w->last = 0;
    w->mark = (__typeof__(w->mark)){0};
    if (w->prefix >= ANSI_CSI) w->prefix = 0;
}
static void set_style(struct window *w, unsigned bits, int on)
{
    w->style = on ? w->style | bits : w->style & ~bits;
}
static void attributes(struct window *w)
{
    const uint16_t *a = w->params;
    for (unsigned i = 0; i <= w->index; i++) {
        unsigned n = a[i];
        if (!n) {
            pen_reset(w);
            continue;
        }
        pen_begin(w);
        if (n == 1) set_style(w, WM_BOLD, 1);
        else if (n == 2) w->dim = 1;
        else if (n == 4) set_style(w, WM_UNDERLINE, 1);
        else if (n == 5) {
            set_style(w, WM_BLINK, 1);
            has_blink = 1;
        } else if (n == 7) w->reverse = 1;
        else if (n == 22) {
            set_style(w, WM_BOLD, 0);
            w->dim = 0;
        } else if (n == 24) set_style(w, WM_UNDERLINE, 0);
        else if (n == 25) set_style(w, WM_BLINK, 0);
        else if (n == 27) w->reverse = 0;
        else if (n >= 30 && n <= 37) w->fg = ansi_color(n - 30);
        else if (n == 39) w->fg = w->base_fg;
        else if (n >= 40 && n <= 47) w->bg = ansi_color(n - 40);
        else if (n == 49) w->bg = w->base_bg;
        else if (n >= 90 && n <= 97) w->fg = ansi_color(n - 90 + 8);
        else if (n >= 100 && n <= 107) w->bg = ansi_color(n - 100 + 8);
        else if (n == 38 || n == 48) {
            unsigned color, left = w->index - i;
            if (left >= 2 && a[i + 1] == 5) {
                color = indexed_color(a[i + 2] & 255);
                i += 2;
            } else if (left >= 4 && a[i + 1] == 2) {
                color = nearest_color(a[i + 2] & 255, a[i + 3] & 255, a[i + 4] & 255);
                i += 4;
            } else return;
            if (n == 38) w->fg = color;
            else w->bg = color;
        }
    }
}
static void touch(unsigned id, struct text_damage *d, unsigned y, unsigned left, unsigned right)
{
    if (left >= right || surfaces[id].mode || !shown(id)) return;
    mark(d, left, y);
    mark(d, right - 1, y);
}
static void touch_rows(unsigned id, struct text_damage *d, unsigned first, unsigned last)
{
    for (unsigned y = first; y <= last; y++) touch(id, d, y, 0, width(&windows[id]));
}
static void wipe(unsigned id, struct text_damage *d, unsigned y, unsigned left, unsigned right)
{
    struct window *w = &windows[id];
    for (unsigned x = left; x < right; x++)
        w->text[w->area.y + y][w->area.x + x] = blank(w);
    touch(id, d, y, left, right);
}
/* A window that shrinks invalidates its scroll region. */
static int regional(const struct window *w)
{
    return w->bottom > w->top && w->bottom < height(w);
}
static void line_feed(unsigned id, struct text_damage *d, int reverse)
{
    struct window *w = &windows[id];
    unsigned top = regional(w) ? w->top : 0, bottom = regional(w) ? w->bottom : height(w) - 1;
    if (w->row == (reverse ? top : bottom)) {
        scroll_rows(w, top, bottom, 1, reverse);
        touch_rows(id, d, top, bottom);
    } else if (reverse) {
        if (w->row) w->row--;
    } else if (w->row + 1 < height(w))
        w->row++;
}
static int wrap_pending(const struct window *w)
{
    return w->pending && w->col + 1 == width(w);
}
static void wrap(unsigned id, struct text_damage *d)
{
    struct window *w = &windows[id];
    if (wrap_pending(w)) {
        w->col = 0;
        line_feed(id, d, 0);
    }
    w->pending = 0;
}
static void put_cell(unsigned id, struct text_damage *d, unsigned glyph, unsigned lines)
{
    struct window *w = &windows[id];
    wrap(id, d);
    struct wm_cell c = cell(w, glyph);
    c.style |= lines;
    w->text[w->area.y + w->row][w->area.x + w->col] = c;
    touch(id, d, w->row, w->col, w->col + 1);
    if (w->col + 1 < width(w)) w->col++;
    else w->pending = !w->nowrap;
}
static void put_code(unsigned id, struct text_damage *d, unsigned code)
{
    struct window *w = &windows[id];
    unsigned glyph = REPLACEMENT, lines = 0;
    /* Joiners, combining marks and variation selectors take no cell. */
    if ((code >= 0x80 && code < WM_LATIN_FIRST) || (code >= 0x300 && code <= 0x36f) ||
        (code >= 0x200b && code <= 0x200f) || (code >= 0xfe00 && code <= 0xfe0f) || code == 0xfeff)
        return;
    if (code < 0x80) glyph = code;
    else if (code <= WM_LATIN_LAST) glyph = WM_SLOTS + code - WM_LATIN_FIRST;
    else if (code >= WM_BOX_FIRST && code <= WM_BOX_LAST) {
        lines = (unsigned)wm_box[code - WM_BOX_FIRST] << WM_BOX_SHIFT;
        glyph = lines ? ' ' : code == 0x2571 ? '/' : code == 0x2572 ? '\\' : 'X';
    } else
        for (unsigned i = 0; i < WM_EXTRA; i++)
            if (wm_extra[i] == code) glyph = WM_SLOTS + WM_LATIN + i;
    w->last = code;
    put_cell(id, d, glyph, lines);
}
/* Bytes that are no UTF-8 show the font slot they always did. */
static void utf_flush(unsigned id, struct text_damage *d)
{
    struct window *w = &windows[id];
    for (unsigned i = 0; i < w->utf_used; i++) put_cell(id, d, w->utf[i], 0);
    w->utf_used = w->utf_need = 0;
}
static void utf_byte(unsigned id, struct text_damage *d, uint8_t c)
{
    struct window *w = &windows[id];
    if (w->utf_need) {
        /* Reject overlong forms, surrogates and values above U+10FFFF. */
        unsigned low = 0x80, high = 0xbf, lead = w->utf[0];
        if (w->utf_used == 1) {
            if (lead == 0xe0) low = 0xa0;
            if (lead == 0xed) high = 0x9f;
            if (lead == 0xf0) low = 0x90;
            if (lead == 0xf4) high = 0x8f;
        }
        if (c >= low && c <= high) {
            w->utf[w->utf_used++] = c;
            if (w->utf_used < w->utf_need) return;
            unsigned code = lead & (0x7fu >> w->utf_need);
            for (unsigned i = 1; i < w->utf_need; i++) code = (code << 6) | (w->utf[i] & 63);
            w->utf_used = w->utf_need = 0;
            put_code(id, d, code);
            return;
        }
        utf_flush(id, d);
    }
    if (c >= 0xc2 && c <= 0xf4) {
        w->utf[w->utf_used++] = c;
        w->utf_need = c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
    } else put_cell(id, d, c, 0);
}
/* Programs read replies as keyboard input. Send all of one or nothing. */
static void reply(struct window *w, const char *text, unsigned count)
{
    if ((uint8_t)(w->tail - w->head - 1) < count) return;
    while (count--) w->queue[w->head++] = (uint8_t)*text++;
}
static unsigned decimal(char *out, unsigned n)
{
    unsigned used = 0;
    if (n >= 100) out[used++] = '0' + n / 100 % 10;
    if (n >= 10) out[used++] = '0' + n / 10 % 10;
    out[used++] = '0' + n % 10;
    return used;
}
static void reply_pair(struct window *w, const char *lead, unsigned a, unsigned b, char end)
{
    char text[16];
    unsigned n = 0;
    while (*lead) text[n++] = *lead++;
    n += decimal(text + n, a);
    text[n++] = ';';
    n += decimal(text + n, b);
    text[n++] = end;
    reply(w, text, n);
}
static void save_mark(struct window *w)
{
    w->mark = (__typeof__(w->mark)){w->col, w->row, w->fg, w->bg, w->style, w->reverse,
                                    w->dim, w->ansi_pen, w->pending, 1};
}
static void restore_mark(struct window *w)
{
    w->pending = 0;
    if (!w->mark.valid) {
        w->col = w->row = 0;
        return;
    }
    w->col = min(w->mark.col, width(w) - 1);
    w->row = min(w->mark.row, height(w) - 1);
    if (w->mark.pen) pen_begin(w);
    else pen_reset(w);
    w->fg = w->mark.fg;
    w->bg = w->mark.bg;
    w->style = w->mark.style;
    w->reverse = w->mark.reverse;
    w->dim = w->mark.dim;
    w->pending = w->mark.pending;
}
static void shift_cells(unsigned id, struct text_damage *d, unsigned n, int insert)
{
    struct window *w = &windows[id];
    unsigned end = width(w), x = w->col;
    struct wm_cell *line = &w->text[w->area.y + w->row][w->area.x];
    n = min(n, end - x);
    if (insert)
        for (unsigned i = end; i > x + n; i--) line[i - 1] = line[i - 1 - n];
    else
        for (unsigned i = x; i + n < end; i++) line[i] = line[i + n];
    wipe(id, d, w->row, insert ? x : end - n, insert ? x + n : end);
    touch(id, d, w->row, x, end);
}
static void ansi_control(unsigned id, struct text_damage *d, unsigned c)
{
    struct window *w = &windows[id];
    unsigned wide = width(w), high = height(w), arg = w->params[0], n = arg ? arg : 1, second = w->params[1];
    unsigned top = regional(w) ? w->top : 0, bottom = regional(w) ? w->bottom : high - 1;
    if (w->marker) {
        if (w->marker == '?' && (c == 'h' || c == 'l'))
            for (unsigned i = 0; i <= w->index; i++) {
                if (w->params[i] == 7) w->nowrap = c == 'l';
                if (w->params[i] == 25) {
                    w->visible = c == 'h';
                    restart_cursor(id);
                }
            }
        return;
    }
    switch (c) {
    case 'm': attributes(w); return;
    case 'n':
        if (arg == 5) reply(w, "\033[0n", 4);
        if (arg == 6) reply_pair(w, "\033[", w->row + 1, w->col + 1, 'R');
        return;
    case 't':
        if (arg == 18) reply_pair(w, "\033[8;", high, wide, 't');
        return;
    case 'c':
        if (!arg) reply(w, "\033[?1;2c", 7);
        return;
    case 's': save_mark(w); return;
    case 'u': restore_mark(w); return;
    case 'b':
        if (w->last)
            for (n = min(n, wide * high); n; n--) put_code(id, d, w->last);
        return;
    case 'J':
        if (arg > 2) break;
        for (unsigned y = arg ? 0 : w->row; y < (arg == 1 ? w->row + 1 : high); y++)
            wipe(id, d, y, !arg && y == w->row ? w->col : 0, arg == 1 && y == w->row ? w->col + 1 : wide);
        break;
    case 'K':
        if (arg <= 2) wipe(id, d, w->row, arg ? 0 : w->col, arg == 1 ? w->col + 1 : wide);
        break;
    case 'X': wipe(id, d, w->row, w->col, min(w->col + n, wide)); break;
    case '@': shift_cells(id, d, n, 1); break;
    case 'P': shift_cells(id, d, n, 0); break;
    case 'L':
    case 'M':
        if (w->row < top || w->row > bottom) break;
        top = w->row;
        w->col = 0;
        /* fall through */
    case 'S':
    case 'T':
        scroll_rows(w, top, bottom, n, c == 'L' || c == 'T');
        touch_rows(id, d, top, bottom);
        break;
    /* The margins stop the cursor only when it starts inside them. */
    case 'F': w->col = 0; /* fall through */
    case 'A': {
        unsigned stop = w->row >= top ? top : 0;
        w->row = w->row > stop + n ? w->row - n : stop;
        break;
    }
    case 'E': w->col = 0; /* fall through */
    case 'B':
    case 'e': w->row = min(w->row + n, w->row <= bottom ? bottom : high - 1); break;
    case 'C':
    case 'a': w->col = min(w->col + n, wide - 1); break;
    case 'D': w->col = w->col > n ? w->col - n : 0; break;
    case 'G':
    case '`': w->col = min(n, wide) - 1; break;
    case 'd': w->row = min(n, high) - 1; break;
    case 'H':
    case 'f':
        w->row = min(n, high) - 1;
        w->col = min(second ? second : 1, wide) - 1;
        break;
    case 'I': w->col = min((w->col / TAB_STOP + min(n, wide)) * TAB_STOP, wide - 1); break;
    case 'Z':
        while (n-- && w->col) w->col = (w->col - 1) / TAB_STOP * TAB_STOP;
        break;
    case 'r':
        if (!second || second > high) second = high;
        if (n >= second) break;
        w->top = n - 1;
        w->bottom = second == high && n == 1 ? 0 : second - 1;
        w->col = w->row = 0;
        break;
    default: return;
    }
    w->pending = 0;
}
/* Second byte after ESC. Returns zero for a Level 2 code. */
static int ansi_escape(unsigned id, struct text_damage *d, unsigned c)
{
    struct window *w = &windows[id];
    unsigned next = 0;
    switch (c) {
    case '[':
        next = ANSI_CSI;
        w->index = w->marker = w->invalid = 0;
        for (unsigned i = 0; i < sizeof(w->params) / sizeof(w->params[0]); i++) w->params[i] = 0;
        break;
    case ']':
    case '^':
    case '_':
    case 'P':
    case 'X': next = ANSI_STRING; break;
    case '(': next = ANSI_CHARSET; break;
    case '7': save_mark(w); break;
    case '8': restore_mark(w); break;
    case 'E': w->col = 0; /* fall through */
    case 'D': w->pending = 0; line_feed(id, d, 0); break;
    case 'M': w->pending = 0; line_feed(id, d, 1); break;
    case 'c':
        ansi_reset(w);
        w->visible = 1;
        w->col = w->row = 0;
        for (unsigned y = 0; y < height(w); y++) wipe(id, d, y, 0, width(w));
        break;
    default: return 0;
    }
    w->prefix = next;
    return 1;
}
static void ansi_sequence(unsigned id, struct text_damage *d, uint8_t c)
{
    struct window *w = &windows[id];
    if (w->prefix == ANSI_CHARSET) {
        w->charset = c == '0';
        w->prefix = 0;
    } else if (w->prefix == ANSI_CSI) {
        uint16_t *n = &w->params[w->index];
        if (c >= '0' && c <= '9') *n = min(*n * 10u + c - '0', ANSI_MAX);
        else if (c == ';' || c == ':') {
            if (w->index + 1 < sizeof(w->params) / sizeof(w->params[0])) w->index++;
            else w->invalid = 1;
        } else if (c >= '<' && c <= '?') w->marker = c;
        else if (c >= '@' && c <= '~') {
            w->prefix = 0;
            if (!w->invalid) ansi_control(id, d, c);
        } else w->invalid = 1; /* An intermediate byte selects a function we lack. */
    }
}
/* Returns nonzero when the byte needs no Level 2 processing. */
static int ansi_byte(unsigned id, struct text_damage *d, uint8_t c)
{
    struct window *w = &windows[id];
    unsigned x = w->col, y = w->row;
    int done = 1;
    if (w->prefix >= ANSI_CSI) {
        if (c == C0_ESC) w->prefix = C0_ESC;
        else if (c == C0_CAN || c == C0_SUB) w->prefix = 0;
        else if (c >= ' ') ansi_sequence(id, d, c);
        else if (w->prefix == ANSI_STRING) w->prefix = 0; /* BEL, or a lost terminator */
    } else if (w->prefix) {
        if (w->prefix != C0_ESC || w->need || !ansi_escape(id, d, c)) return 0;
    } else if (c < ' ') {
        utf_flush(id, d);
        if (c == C0_LF) {
            w->pending = 0;
            line_feed(id, d, 0);
        } else if (c == C0_BS && wrap_pending(w)) w->pending = 0;
        else {
            /* Colors do not move the cursor. Everything else sees it on the next line. */
            if (c == C0_CR) w->pending = 0;
            else if (c != C0_ESC && c != 5 && c != 7 && c != 31) wrap(id, d);
            done = 0;
        }
    } else if (c >= 0x80) utf_byte(id, d, c);
    else {
        utf_flush(id, d);
        /* DEC line drawing, j to x. */
        static const uint16_t dec[] = {0x2518, 0x2510, 0x250c, 0x2514, 0x253c, '-', '-', 0x2500,
                                       '-', '-', 0x251c, 0x2524, 0x2534, 0x252c, 0x2502};
        put_code(id, d, w->charset && c >= 'j' && c <= 'x' ? dec[c - 'j'] : c);
    }
    if (id == focus && (x != w->col || y != w->row)) {
        touch(id, d, min(y, height(w) - 1), x, x + 1);
        touch(id, d, w->row, w->col, w->col + 1);
    }
    return done;
}
