/* ANSI and UTF-8 in text windows, checked by hand and against lib/terminal. */
#include "../../../../lib/terminal/vt.h"

static unsigned glyph_at(unsigned y, unsigned x) { return windows[0].text[y][x].glyph; }
static void row_is(unsigned y, const char *text)
{
    for (unsigned x = 0; text[x]; x++) {
        if (glyph_at(y, x) == (uint8_t)text[x]) continue;
        printf("Row %u column %u: glyph %u, expected '%s'\n", y, x, glyph_at(y, x), text);
        abort();
    }
}
static void answer(const char *text)
{
    while (*text) assert(q9a_driver_dispatch(0, Q9D_READ, 0, 0) == (uint8_t)*text++);
    assert(q9a_driver_dispatch(0, Q9D_READ, 0, 0) == -1);
}
static void cursor_is(unsigned row, unsigned col) { assert(windows[0].row == row && windows[0].col == col); }
static void record(const char *text)
{
    while (*text) assert(!q9a_driver_dispatch(0, Q9D_WRITE_RECORD, (uint8_t)*text++, 0));
}
static void ansi_sequences(void)
{
    struct window *w = &windows[0];
    SEND(0, "\033c\033[2J\033[H\033[1;33mBold\033[0m plain");
    row_is(0, "Bold plain");
    assert(w->text[0][0].style == WM_BOLD && (w->text[0][0].attr & 15) == 6);
    assert(!w->text[0][5].style && w->text[0][5].attr == 15);
    /* The pager asks for the size this way and restores the cursor. */
    SEND(0, "\0337\033[999;999H\033[6n\0338!");
    answer("\033[24;80R");
    row_is(0, "Bold plain!");
    SEND(0, "\033[5n\033[c\033[18t");
    answer("\033[0n\033[?1;2c\033[8;24;80t");
    /* A sequence may arrive one byte at a time. */
    const char *split = "\033[3;5Hhere\033[1K\033[31;42mX\033[m";
    while (*split) send(0, split++, 1);
    row_is(2, "        X");
    assert(w->text[2][8].attr == (4 | 2 << 4));
    SEND(0, "\033[2;1Habcdef\033[2;3H\033[2P\033[1@\033[2;1H\033[X");
    row_is(1, " b ef  ");
    /* Colors return to those of the window, which may not be white on black. */
    SEND(0, "\033\x32\002\033\x33\001\033[4;1H\033[91;7mA\033[27mB\033[2;39mC\033[0mD\033\x32\017\033\x33\000");
    assert(w->text[3][0].attr == (1 | 12 << 4) && w->text[3][1].attr == (12 | 1 << 4));
    assert(w->text[3][2].attr == (2 | 1 << 4) && w->text[3][3].attr == (2 | 1 << 4));
    SEND(0, "\033[38;5;196mR\033[48;2;0;0;0;38:5:21mB\033[0m\033[2mg\033[0m");
    assert((w->text[3][4].attr & 15) == 12 || (w->text[3][4].attr & 15) == 4);
    assert((w->text[3][5].attr & 15) == 1 && (w->text[3][6].attr & 15) == 7);
    /* The editor scrolls its text between a title and a status line. */
    SEND(0, "\033[2J\033[H" "title\033[24;1Hstatus\033[2;1Hone\033[3;1Htwo\033[23;1Hlast");
    SEND(0, "\033[2;23r\033[23;1H\033D\033D\033[r");
    row_is(0, "title"); row_is(23, "status"); row_is(20, "last"); row_is(1, "   ");
    SEND(0, "\033[2;23r\033[2;1H\033M\033[r");
    row_is(0, "title"); row_is(23, "status"); row_is(21, "last");
    /* Text on the last cell must not scroll the screen. */
    SEND(0, "\033[24;80HZ");
    assert(glyph_at(23, 79) == 'Z' && w->pending);
    row_is(0, "title"); cursor_is(23, 79);
    SEND(0, "\b");
    cursor_is(23, 79);
    SEND(0, "Yz");
    assert(glyph_at(22, 79) == 'Y' && glyph_at(23, 0) == 'z');
    SEND(0, "\033[?7l\033[1;79HABCD\033[?7h\033[?25l");
    assert(glyph_at(0, 78) == 'A' && glyph_at(0, 79) == 'D' && !w->visible);
    SEND(0, "\033[?25h");
    assert(w->visible);
    /* Unknown, private, overlong and canceled sequences print nothing. */
    SEND(0, "\033[2J\033[H\033[?1000h\033[?1006l\033[>1u\033[2 q\033]0;title\007\033]8;;x\033\\\033Pq\033\\\033(B\033[12\030ok");
    SEND(0, "\033[1;1;1;1;1;1;1;1;1;1;1;1;1;1;1;1;1;1;1mok");
    row_is(0, "okok "); assert(!w->text[0][2].style);
    /* Level 2 codes and ANSI share a window. */
    SEND(0, "\014\033\x32\004A\002\045\042B\037\042C\037\043\033[1mD\033[0mE\033\x32\017");
    assert(glyph_at(0, 0) == 'A' && w->text[0][0].attr == 4 && glyph_at(2, 5) == 'B');
    assert(w->text[2][6].style == WM_UNDERLINE && w->text[2][7].style == WM_BOLD && !w->text[2][8].style);
    /* A full line and its line end move down once, as records and as a span. */
    char full[82];
    memset(full, 'f', 80); full[80] = '\r'; full[81] = 0;
    SEND(0, "\014"); record(full); record("next\r");
    row_is(1, "next"); cursor_is(2, 0);
    SEND(0, "\014"); full[80] = 0; send(0, full, 80); SEND(0, "\033[0m\r\nnext");
    row_is(1, "next");
    /* The line editor backs over a full line one column at a time. */
    SEND(0, "\014"); send(0, full, 80); SEND(0, "\b \b\bX");
    assert(glyph_at(0, 79) == ' ' && glyph_at(0, 78) == 'X');
    /* Off restores the terminal of earlier releases, byte for byte. */
    SEND(0, "\014\005\045\000\303\244");
    assert(glyph_at(0, 0) == 0303 && glyph_at(0, 1) == 0244);
    SEND(0, "\014\033[1mx");
    row_is(0, "1mx");
    SEND(0, "\014"); send(0, full, 80);
    cursor_is(1, 0);
    SEND(0, "\005\045\001\014");
    assert(w->ansi);
    puts("PASS ANSI colors, reports, regions, last column, Level 2 mix, records and off switch");
}
/* The selected font has distinct ink for each extended letter, and a shorter font falls back. */
static void extended_ink(void)
{
    struct wm_font_view f = font_view(0);
    assert(f.glyphs == WM_GLYPHS);
    for (unsigned g = WM_SLOTS + 1; g < WM_GLYPHS; g++) {
        uint64_t ink = 0, differs = 0;
        for (unsigned y = 0; y < f.height; y++) {
            ink |= glyph_row(g, y, f.width, &f);
            differs |= glyph_row(g, y, f.width, &f) ^ glyph_row('?', y, f.width, &f);
        }
        assert(ink && differs);
    }
    f.glyphs = WM_SLOTS;
    for (unsigned y = 0; y < f.height; y++)
        assert(glyph_row(WM_GLYPHS - 1, y, f.width, &f) == glyph_row('?', y, f.width, &f));
}
static void unicode_text(void)
{
    struct window *w = &windows[0];
    SEND(0, "\014\303\244\303\266\303\274\303\237\303\204\342\202\254\342\200\223\360\237\230\200.");
    static const uint16_t latin[] = {0xe4, 0xf6, 0xfc, 0xdf, 0xc4};
    for (unsigned i = 0; i < 5; i++) assert(glyph_at(0, i) == WM_SLOTS + latin[i] - WM_LATIN_FIRST);
    assert(glyph_at(0, 5) >= WM_SLOTS + WM_LATIN && glyph_at(0, 5) < WM_GLYPHS);
    assert(glyph_at(0, 6) >= WM_SLOTS + WM_LATIN && glyph_at(0, 7) == '?' && glyph_at(0, 8) == '.');
    cursor_is(0, 9);
    /* Every split point of a character gives the same result. */
    SEND(0, "\014\342"); SEND(0, "\202"); assert(!w->col); SEND(0, "\254");
    cursor_is(0, 1);
    /* Box drawing connects without help from the font. */
    SEND(0, "\014\342\224\214\342\224\200\342\225\256\033(0lqk\033(B" "q");
    enum { TOP_LEFT = WM_STROKES | WM_STROKE_S | WM_STROKE_E, ACROSS = WM_STROKES | WM_STROKE_W | WM_STROKE_E,
           TOP_RIGHT = WM_STROKES | WM_STROKE_S | WM_STROKE_W };
    static const uint16_t box[] = {TOP_LEFT, ACROSS, TOP_RIGHT, TOP_LEFT, ACROSS, TOP_RIGHT, 'q'};
    for (unsigned i = 0; i < 7; i++) assert(glyph_at(0, i) == box[i] && !w->text[0][i].style);
    /* Strokes meet at the cell edges and in the middle for every cell size, odd widths included. */
    static const uint8_t sizes[][2] = {{8, 16}, {12, 32}, {24, 32}, {15, 22}, {24, 45}, {30, 45}};
    for (unsigned i = 0; i < 6; i++) {
        unsigned wide = sizes[i][0], high = sizes[i][1], middle = high / 2 - 2, center = 2 * (wide / 2 - 1);
        uint64_t full = (UINT64_C(1) << (2 * wide)) - 1, post = UINT64_C(15) << center;
        assert(stroke_row(ACROSS, middle, wide, high) == full && !stroke_row(ACROSS, 0, wide, high));
        assert(stroke_row(WM_STROKES | WM_STROKE_N | WM_STROKE_S, 0, wide, high) == post);
        assert(stroke_row(TOP_LEFT, high - 1, wide, high) == post && !stroke_row(TOP_LEFT, middle - 1, wide, high));
        assert((stroke_row(TOP_LEFT, middle, wide, high) | stroke_row(TOP_RIGHT, middle, wide, high)) == full);
        assert((stroke_row(TOP_LEFT, middle, wide, high) & stroke_row(TOP_RIGHT, middle, wide, high)) == post);
    }
    /* Bytes that are no UTF-8 keep their old symbols. */
    SEND(0, "\014\344x\300\200\355\240\200\303\303\244\r\n\342\202\033[1mB\033[0m\377");
    static const uint16_t old[] = {0344, 'x', 0300, 0200, 0355, 0240, 0200, 0303, WM_SLOTS + 0xe4 - WM_LATIN_FIRST};
    for (unsigned i = 0; i < 9; i++) assert(glyph_at(0, i) == old[i]);
    assert(glyph_at(1, 0) == 0342 && glyph_at(1, 1) == 0202 && glyph_at(1, 2) == 'B' && glyph_at(1, 3) == 0377);
    /* Overlays save and restore extended characters. */
    SEND(0, "\014\303\244\342\202\254\033\042\001\000\000\012\004\017\001hidden\033\043");
    assert(glyph_at(0, 0) == WM_SLOTS + 0xe4 - WM_LATIN_FIRST && glyph_at(0, 1) >= WM_SLOTS + WM_LATIN);
    /* The checked-in fonts have distinct ink for each letter at every size. */
    static const unsigned columns[] = {80, 40, 0};
    for (unsigned i = 0; i < 3; i++) {
        grid(columns[i]); cols = grid_cols; rows = grid_rows;
        extended_ink();
    }
    screen_mode(80);
    SEND(0, "\014");
    puts("PASS UTF-8 letters, euro, box drawing, split and invalid input, overlays and font coverage");
}
static uint32_t seed = 0x51394e54;
static unsigned pick(unsigned n)
{
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 8) % n;
}
/* Both emulators must agree on every cell after any mix of these commands. */
static void compare_emulators(void)
{
    static struct vt v;
    struct window *w = &windows[0];
    enum { ROUNDS = 20000 };
    unsigned region = 0;
    SEND(0, "\033c");
    vt_init(&v, 80, 24);
    for (unsigned round = 0; round < ROUNDS; round++) {
        char s[96];
        int n = 0;
        unsigned a = pick(26), b = pick(84), k = pick(5);
        switch (pick(16)) {
        case 0: case 1: case 2: case 3:
            for (unsigned i = pick(90) + 1; i && n < 90; i--) s[n++] = (char)(33 + pick(94));
            break;
        case 4: n = snprintf(s, sizeof s, "\r\n"); break;
        case 5: n = snprintf(s, sizeof s, "\n"); break;
        case 6: n = snprintf(s, sizeof s, "\033[%u;%uH", a, b); break;
        case 7: n = snprintf(s, sizeof s, "\033[%u%c", pick(4), pick(2) ? 'J' : 'K'); break;
        case 8: n = snprintf(s, sizeof s, "\033[%u%c", k, "@PX"[pick(3)]); break;
        case 9: n = snprintf(s, sizeof s, "\033[%u%c\r", k, "LMST"[pick(4)]); break;
        case 10: n = snprintf(s, sizeof s, "\033[%u%c", k, region ? "CDGd"[pick(4)] : "ABCDEFGd"[pick(8)]); break;
        case 11: n = snprintf(s, sizeof s, "\033[%u;%u;%um", pick(2) * 7, 30 + pick(8), 40 + pick(8)); break;
        case 12: n = snprintf(s, sizeof s, "\033[%u;%um", 90 + pick(8), pick(2) ? 1 : 22); break;
        case 13: n = snprintf(s, sizeof s, "\033[%u;5;%um", pick(2) ? 38 : 48, pick(256)); break;
        case 14:
            region = pick(2);
            n = region ? snprintf(s, sizeof s, "\033[%u;%ur", 1 + pick(10), 12 + pick(12)) : snprintf(s, sizeof s, "\033[r");
            break;
        default: n = snprintf(s, sizeof s, "%s", pick(2) ? "\033M" : "\033[0m"); break;
        }
        send(0, s, (unsigned)n);
        vt_feed(&v, (const uint8_t *)s, (unsigned)n);
        const struct vt_page *p = &v.pages[0];
        if (w->row != p->cur.y || w->col != p->cur.x || !!wrap_pending(w) != !!p->wrap)
            printf("round %u after ESC%s: got %u,%u %d expected %u,%u %u\n", round, s + (*s == 27),
                   w->row, w->col, wrap_pending(w), p->cur.y, p->cur.x, p->wrap);
        assert(w->row == p->cur.y && w->col == p->cur.x && !!wrap_pending(w) == !!p->wrap);
        for (unsigned y = 0; y < 24; y++)
            for (unsigned x = 0; x < 80; x++) {
                struct vt_cell c = p->cells[y][x];
                struct wm_cell got = w->text[y][x];
                assert(got.glyph == c.ch);
                if (c.ch == ' ') continue;
                /* Default white is 15 here and 7 there. */
                unsigned fg = ansi_color(c.fg), bg = ansi_color(c.bg);
                unsigned gf = got.attr & 15, gb = got.attr >> 4;
                if (c.style & 4) { unsigned t = fg; fg = bg; bg = t; }
                if (!((gf == fg || (gf == 15 && fg == 7)) && (gb == bg || (gb == 15 && bg == 7))))
                    printf("round %u cell %u,%u got %u/%u expected %u/%u\n", round, y, x, gf, gb, fg, bg);
                assert((gf == fg || (gf == 15 && fg == 7)) && (gb == bg || (gb == 15 && bg == 7)));
                assert(!!(got.style & WM_BOLD) == !!(c.style & 1));
            }
    }
    SEND(0, "\033c");
    printf("PASS %u random commands give the same screen as lib/terminal\n", ROUNDS);
}
static void ansi_test(void)
{
    ansi_sequences();
    unicode_text();
    compare_emulators();
}
