/* Four independent text and graphics surfaces. Only the display backend touches pixels. */
#include "window.h"
#include "abi.h"
#include "graphics.h"
#include "drivers/native.h"

struct rect {
    unsigned x, y, w, h;
};
struct window {
    struct wm_cell text[WM_ROWS][WM_COLS];
    struct rect box;
    uint32_t palette[16];
    unsigned col, row, fg, bg, border, visible, reverse, style, hidden;
    unsigned pointer, font, prefix, command, need, used;
    unsigned char args[9], queue[256];
    uint8_t head, tail;
};
static struct window windows[WM_COUNT];
static struct q9a_console_devices devices;
static unsigned cols, rows, focus, layout, previous, started, native_cols, native_rows;
static unsigned blink_off, has_blink;
static struct rect saved[WM_COUNT];
static unsigned saved_hidden[WM_COUNT];
static unsigned order[WM_COUNT];
enum { GRID, HORIZONTAL, VERTICAL, DEVELOPMENT, FULL, CUSTOM };
static const uint32_t defaults[16] = {0x000000, 0x2040b0, 0x20b040, 0x20b0b0, 0xc03030, 0xb040b0,
                                      0xc09030, 0xdddddd, 0x686868, 0x5080ff, 0x50ff70, 0x50ffff,
                                      0xff6060, 0xff80ff, 0xffe060, 0xffffff};
static void reset_palette(struct window *w)
{
    for (unsigned i = 0; i < 16; i++)
        w->palette[i] = defaults[i];
}
static unsigned inset(void) { return layout == FULL ? 0 : 1; }
static unsigned width(const struct window *w) { return w->box.w - 2 * inset(); }
static unsigned height(const struct window *w) { return w->box.h - 2 * inset(); }
static struct wm_cell cell(const struct window *w, unsigned char c)
{
    unsigned attr = w->reverse ? w->bg + 16 * w->fg : w->fg + 16 * w->bg;
    return (struct wm_cell){c, attr, w->style};
}
static void erase(struct window *w, unsigned row, unsigned x)
{
    for (; x < WM_COLS; x++)
        w->text[row][x] = cell(w, ' ');
}
static void clear(struct window *w)
{
    for (unsigned r = 0; r < WM_ROWS; r++)
        erase(w, r, 0);
    w->row = w->col = 0;
}
static void redraw(void);
#include "buffers.h"
static void span(unsigned x, unsigned y, unsigned count, const struct wm_cell *cells,
                 const uint32_t *palette, unsigned font)
{
    struct wm_span s = {x, y, count, cells, palette, font_view(font)};
    q9a_driver_call(&devices.output, Q9D_BLIT, (uintptr_t)&s, sizeof(s));
}
static int shown(unsigned id)
{
    if (windows[id].hidden)
        return 0;
    if (layout == FULL)
        return id == focus;
    if (layout == HORIZONTAL || layout == VERTICAL)
        return id / 2 == focus / 2;
    if (layout == DEVELOPMENT)
        return id != 3;
    return 1;
}
static void paint(unsigned id, unsigned y, unsigned left, unsigned right)
{
    struct window *w = &windows[id];
    struct rect b = w->box;
    struct wm_cell line[WM_COLS];
    unsigned color = id == focus ? w->border : 8;
    for (unsigned x = left; x < right; x++) {
        if (inset() && (!x || x == b.w - 1 || !y || y == b.h - 1)) {
            unsigned edges = 0;
            if (!y || y == b.h - 1)
                edges |= (x ? WM_LINE_W : 0) | (x + 1 < b.w ? WM_LINE_E : 0);
            if (!x || x == b.w - 1)
                edges |= (y ? WM_LINE_N : 0) | (y + 1 < b.h ? WM_LINE_S : 0);
            line[x] = (struct wm_cell){' ', color, edges};
            if (!y && b.w >= 7 && x > 0 && x < 6)
                line[x] = (struct wm_cell){x == 4 ? '1' + id : "  /w  "[x], color, 0};
        } else {
            line[x] = w->text[y - inset()][x - inset()];
            if (blink_off && (line[x].style & WM_BLINK))
                line[x].glyph = ' ';
            if (id == focus && w->visible && w->row + inset() == y && w->col + inset() == x)
                line[x].style |= WM_CURSOR;
        }
    }
    span(b.x + left, b.y + y, right - left, line + left, w->palette, w->font);
}
/* Cache the topmost window at each cell. Only geometry, visibility and
 * stacking changes affect ownership. Text and graphics writes reuse it. */
static uint8_t owners[WM_ROWS][WM_COLS];
static void map_row(uint8_t *owner, unsigned r)
{
    for (unsigned x = 0; x < cols; ++x)
        owner[x] = WM_COUNT;
    for (unsigned i = 0; i < WM_COUNT; i++) {
        unsigned id = order[i];
        struct rect b = windows[id].box;
        if (shown(id) && r >= b.y && r < b.y + b.h)
            for (unsigned x = b.x; x < b.x + b.w; ++x)
                owner[x] = id;
    }
}
static void compose(unsigned x, unsigned y, unsigned wide, unsigned high, unsigned only)
{
    for (unsigned r = y; r < y + high; ++r) {
        const uint8_t *owner = owners[r];
        for (unsigned k = x; k < x + wide;) {
            unsigned id = owner[k], left = k++;
            while (k < x + wide && owner[k] == id)
                ++k;
            if (only != WM_COUNT && id != only)
                continue;
            if (id == WM_COUNT) {
                /* Clear exposed desktop gaps without blanking visible windows. */
                static const struct wm_cell blank[WM_COLS] = {0};
                span(left, r, k - left, blank, defaults, 0);
                continue;
            }
            struct rect b = windows[id].box;
            struct surface *g = &surfaces[id];
            unsigned pad = inset(), row = r - b.y;
            if (!g->mode || row < pad || row >= b.h - pad) {
                paint(id, row, left - b.x, k - b.x);
                continue;
            }
            unsigned end = k;
            if (left < b.x + pad) {
                paint(id, row, 0, 1);
                ++left;
            }
            if (end > b.x + b.w - pad) {
                paint(id, row, b.w - 1, b.w);
                --end;
            }
            if (left >= end)
                continue;
            struct wm_raster run = {b.x + pad, b.y + pad,  b.w - 2 * pad, b.h - 2 * pad, left - b.x - pad,
                                    row - pad, end - left, g->front,      g->palette,    0,
                                    0,         WM_WIDTH,   WM_HEIGHT};
            if (only == id) {
                run.x0 = g->x0;
                run.y0 = g->y0;
                run.x1 = g->x1;
                run.y1 = g->y1;
            }
            q9a_driver_call(&devices.output, Q9D_RASTER, (uintptr_t)&run, sizeof(run));
        }
    }
}
static void damage(unsigned x, unsigned y, unsigned wide, unsigned high)
{
    compose(x, y, wide, high, WM_COUNT);
}
static void present(unsigned id)
{
    struct surface *g = &surfaces[id];
    if (!g->x1)
        return;
    for (unsigned y = g->y0; y < g->y1; y++)
        for (unsigned x = g->x0; x < g->x1; x++)
            g->front[y * WM_WIDTH + x] = g->back[y * WM_WIDTH + x];
    for (unsigned i = 0; i < 256; i++)
        g->palette[i] = g->colors[i];
    struct rect b = windows[id].box;
    if (shown(id))
        compose(b.x, b.y, b.w, b.h, id);
    g->x0 = WM_WIDTH;
    g->y0 = WM_HEIGHT;
    g->x1 = g->y1 = 0;
}
static void graphics_mode(unsigned id, unsigned mode)
{
    if (mode > 2)
        return;
    struct surface *g = &surfaces[id];
    g->mode = mode;
    g->remaining = 0;
    if (mode) {
        for (unsigned i = 0; i < 256; i++)
            g->colors[i] =
                i < 16 ? windows[id].palette[i]
                       : (((i >> 5) * 255 / 7) << 16) | ((((i >> 2) & 7) * 255 / 7) << 8) | ((i & 3) * 85);
        for (unsigned i = 0; i < sizeof(g->back); ++i)
            g->back[i] = 0;
        dirty_all(g);
        present(id);
    } else if (shown(id)) {
        struct rect b = windows[id].box;
        damage(b.x, b.y, b.w, b.h);
    }
}
static void redraw(void)
{
    for (unsigned r = 0; r < rows; ++r)
        map_row(owners[r], r);
    damage(0, 0, cols, rows);
}
/* A focus change can only reveal cells of the raised window or change
 * the borders and text cursors of the two affected windows. */
static int focus_cell(unsigned id, unsigned x, unsigned y)
{
    const struct window *w = &windows[id];
    unsigned col = x - w->box.x, row = y - w->box.y;
    if (!col || !row || col + 1 == w->box.w || row + 1 == w->box.h)
        return 1;
    return !surfaces[id].mode && w->visible && col == w->col + 1 && row == w->row + 1;
}
static void repaint_focus(unsigned old)
{
    struct rect b = windows[focus].box;
    for (unsigned y = 0; y < rows; ++y) {
        unsigned start = cols;
        for (unsigned x = 0; x < cols; ++x) {
            unsigned before = owners[y][x];
            /* Raising never changes ownership outside the new top window. */
            if (x - b.x < b.w && y - b.y < b.h)
                owners[y][x] = focus;
            unsigned id = owners[y][x];
            if (before != id || ((id == old || id == focus) && focus_cell(id, x, y))) {
                if (start == cols) start = x;
            } else if (start != cols) {
                damage(start, y, x - start, 1);
                start = cols;
            }
        }
        if (start != cols) damage(start, y, cols - start, 1);
    }
}
static void place(struct window *w, struct rect box)
{
    w->box = box;
    /* Keep the cursor row in view when shrinking. */
    if (w->row >= height(w)) {
        unsigned n = w->row - height(w) + 1;
        for (unsigned r = 0; r < WM_ROWS - n; r++)
            for (unsigned x = 0; x < WM_COLS; x++)
                w->text[r][x] = w->text[r + n][x];
        for (unsigned r = WM_ROWS - n; r < WM_ROWS; r++)
            erase(w, r, 0);
        w->row -= n;
    }
    if (w->col >= width(w))
        w->col = width(w) - 1;
}
static void arrange(unsigned mode)
{
    if (mode != FULL && (cols != native_cols || rows != native_rows)) {
        q9a_driver_call(&devices.output, Q9D_GRID, 0, 0);
        cols = native_cols;
        rows = native_rows;
    }
    if (mode == FULL && layout != FULL) {
        previous = layout;
        for (unsigned i = 0; i < WM_COUNT; i++) {
            saved[i] = windows[i].box;
            saved_hidden[i] = windows[i].hidden;
        }
    }
    if (layout == FULL && mode == CUSTOM)
        for (unsigned i = 0; i < WM_COUNT; i++) {
            windows[i].box = saved[i];
            windows[i].hidden = i != focus && saved_hidden[i];
        }
    unsigned half = cols / 2, mid = rows / 2;
    layout = mode;
    for (unsigned i = 0; i < WM_COUNT; i++) {
        struct window *w = &windows[i];
        if (mode != CUSTOM && mode != FULL)
            w->hidden = 0;
        if (mode == CUSTOM) {
            place(w, w->box);
            continue;
        }
        if (mode == DEVELOPMENT && i == 3) {
            place(w, (struct rect){half, mid, cols - half, rows - mid});
            continue;
        }
        unsigned x = i & 1 ? half : 0, y = i & 2 ? mid : 0;
        struct rect b = {x, y, x ? cols - half : half, y ? rows - mid : mid};
        if (mode == FULL)
            b = (struct rect){0, 0, cols, rows};
        if (mode == HORIZONTAL)
            b = (struct rect){0, x ? mid : 0, cols, x ? rows - mid : mid};
        if (mode == VERTICAL)
            b = (struct rect){x, 0, b.w, rows};
        if (mode == DEVELOPMENT && i == 2)
            b = (struct rect){0, mid, cols, rows - mid};
        place(w, b);
    }
    redraw();
}
static void raise_window(unsigned id)
{
    focus = id;
    if (layout == DEVELOPMENT && id == 3)
        layout = GRID;
    windows[id].hidden = 0;
    unsigned j = 0;
    for (unsigned i = 0; i < WM_COUNT; i++)
        if (order[i] != id)
            order[j++] = order[i];
    order[j] = id;
}
static void select_window(unsigned id)
{
    unsigned old = focus;
    int same_layout = layout == CUSTOM || layout == GRID ||
                      (layout == DEVELOPMENT && id != 3) ||
                      ((layout == HORIZONTAL || layout == VERTICAL) && id / 2 == old / 2);
    if (id == old && !windows[id].hidden && order[WM_COUNT - 1] == id)
        return;
    raise_window(id);
    if (same_layout)
        repaint_focus(old);
    else
        arrange(layout);
}
static void screen_mode(unsigned columns)
{
    int64_t size = q9a_driver_call(&devices.output, Q9D_GRID, columns, 0);
    if (size <= 0 || (size & 65535) > WM_COLS || (size & 65535) < 16 || (size >> 16) > WM_ROWS ||
        (size >> 16) < 8)
        return;
    cols = size & 65535;
    rows = size >> 16;
    arrange(FULL);
}
static void action(unsigned key)
{
    if (key >= WM_FIRST && key < WM_NEXT)
        select_window(key - WM_FIRST);
    else if (key == WM_NEXT || key == WM_PREVIOUS) {
        unsigned id = focus;
        do {
            id = (id + (key == WM_NEXT ? 1 : WM_COUNT - 1)) % WM_COUNT;
        } while (id != focus && windows[id].hidden);
        select_window(id);
    } else if (key == WM_MAX) {
        if (layout == FULL)
            arrange(previous);
        else {
            previous = layout;
            arrange(FULL);
        }
    } else if (key == WM_TEXT) {
        windows[focus].prefix = windows[focus].used = windows[focus].need = 0;
        graphics_mode(focus, 0);
    } else if (key == WM_40)
        screen_mode(40);
    else if (key == WM_80)
        screen_mode(80);
    else if (key == WM_NATIVE)
        screen_mode(0);
    else if (key == WM_GRID)
        arrange(GRID);
    else if (key == WM_HORIZONTAL)
        arrange(HORIZONTAL);
    else if (key == WM_VERTICAL)
        arrange(VERTICAL);
    else if (key == WM_DEV) {
        if (focus == 3)
            focus = 0;
        arrange(DEVELOPMENT);
    } else if (key >= WM_LEFT && key <= WM_DOWN) {
        unsigned id = focus;
        if (layout == HORIZONTAL || layout == VERTICAL)
            id ^= 1;
        else if (key == WM_LEFT)
            id &= ~1U;
        else if (key == WM_RIGHT)
            id |= 1;
        else if (key == WM_UP)
            id &= ~2U;
        else
            id |= 2;
        select_window(id);
    }
}
static void scroll(struct window *w)
{
    for (unsigned r = 1; r < height(w); r++)
        for (unsigned x = 0; x < WM_COLS; x++)
            w->text[r - 1][x] = w->text[r][x];
    erase(w, height(w) - 1, 0);
    w->row = height(w) - 1;
}
static void escape(unsigned id, unsigned prefix, unsigned code)
{
    struct window *w = &windows[id];
    const unsigned char *a = w->args;
    if (prefix == 0x1b && code >= 0x71 && code <= 0x7e) {
        if (code == 0x71)
            graphics_mode(id, a[0]);
        else if (surfaces[id].mode) {
            if (code == 0x7a)
                present(id);
            else
                draw(&surfaces[id], code, a);
        }
        return;
    }
    if (prefix == 2) {
        unsigned x = a[0] - 32U, y = a[1] - 32U;
        if (x < width(w) && y < height(w)) {
            w->col = x;
            w->row = y;
        }
    } else if (prefix == 5) {
        if (code == 0x20 || code == 0x21)
            w->visible = code & 1;
    } else if (prefix == 0x1f) {
        if (code == 0x20 || code == 0x21)
            w->reverse = !(code & 1);
        if (code == 0x22)
            w->style |= WM_UNDERLINE;
        if (code == 0x23)
            w->style &= ~WM_UNDERLINE;
        if (code == 0x24) {
            w->style |= WM_BLINK;
            has_blink = 1;
        }
        if (code == 0x25)
            w->style &= ~WM_BLINK;
    } else
        switch (code) {
        case 0x29:
            define_buffer(a);
            return;
        case 0x2a:
            kill_buffer(word(a));
            redraw();
            return;
        case 0x2b:
            begin_load(id, a);
            return;
        case 0x39: { /* GCSet, group zero hides the pointer. */
            struct buffer *b = lookup(word(a));
            if (!a[0])
                w->pointer = 0;
            else if (b && b->format == 0x86)
                w->pointer = b->key;
            return;
        }
        case 0x3a:
            if (word(a) && !font_view(word(a)).bytes)
                return;
            w->font = word(a);
            break;
        case 0x20: { /* DWSet: the current screen omits the border parameter. */
            struct rect b = {a[1], a[2], a[3], a[4]};
            if ((a[0] == 1 || a[0] == 2) && !b.x && !b.y && b.w == (a[0] == 1 ? 40 : 80) && b.h == 24 &&
                a[5] < 16 && a[6] < 16 && a[7] < 16) {
                focus = id;
                w->fg = a[5];
                w->bg = a[6];
                w->border = a[7];
                clear(w);
                screen_mode(b.w);
                return;
            }
            if (b.w < 4 || b.h < 3 || b.x + b.w > native_cols || b.y + b.h > native_rows || a[5] > 15 ||
                a[6] > 15 || (a[0] && a[7] > 15))
                return;
            if (layout == FULL)
                arrange(GRID);
            layout = CUSTOM;
            w->box = b;
            w->fg = a[5];
            w->bg = a[6];
            if (a[0])
                w->border = a[7];
            clear(w);
            raise_window(id);
            arrange(CUSTOM);
            return;
        }
        case 0x21:
            select_window(id);
            return;
        case 0x24:
            if (layout == FULL)
                arrange(GRID);
            layout = CUSTOM;
            w->hidden = 1;
            if (id == focus) {
                for (unsigned i = 0; i < WM_COUNT; i++)
                    if (!windows[i].hidden) {
                        raise_window(i);
                        redraw();
                        return;
                    }
                w->hidden = 0;
            }
            redraw();
            return;
        case 0x70: /* Q9 layout extension */
            if (a[0] > 6)
                return;
            raise_window(id);
            if (a[0] <= DEVELOPMENT) {
                if (a[0] == DEVELOPMENT && focus == 3)
                    focus = 0;
                arrange(a[0]);
            } else
                screen_mode(a[0] == 4 ? 0 : a[0] == 5 ? 80 : 40);
            return;
        case 0x30:
            reset_palette(w);
            break;
        case 0x31:
            if (a[0] < 16 && a[1] < 64) {
                unsigned c = a[1]; /* CoCo RGB palette bits: R G B r g b */
                unsigned r = ((c >> 4) & 2) | ((c >> 2) & 1), g = ((c >> 3) & 2) | ((c >> 1) & 1),
                         b = ((c >> 2) & 2) | (c & 1);
                w->palette[a[0]] = (r * 85 << 16) | (g * 85 << 8) | b * 85;
            }
            break;
        case 0x32:
            if (a[0] < 16)
                w->fg = a[0];
            return;
        case 0x33:
            if (a[0] < 16)
                w->bg = a[0];
            return;
        case 0x34:
            if (a[0] < 16)
                w->border = a[0];
            break;
        default:
            return;
        }
    if (shown(id))
        damage(w->box.x, w->box.y, w->box.w, w->box.h);
}
static unsigned parameters(unsigned prefix, unsigned code)
{
    if (prefix == 5)
        return code >= 0x22 && code <= 0x24;
    if (prefix != 0x1b)
        return 0;
    if (code >= 0x71)
        return gfx_length(code);
    if (code == 0x20)
        return 8;
    if (code == 0x70)
        return 1;
    if (code == 0x29)
        return 4;
    if (code == 0x2b)
        return 9;
    if (code == 0x2a || code == 0x39 || code == 0x3a || code == 0x31)
        return 2;
    return code >= 0x32 && code <= 0x34;
}
/* Damage belongs to one synchronous write. Keep cursor movement off the
 * display until the final cell is known. A scroll subsumes earlier changes. */
struct text_damage {
    uint64_t rows;
    unsigned full;
    uint8_t left[WM_ROWS], right[WM_ROWS];
};
static void mark(struct text_damage *d, unsigned x, unsigned y)
{
    uint64_t bit = UINT64_C(1) << y;
    if (!(d->rows & bit)) {
        d->rows |= bit;
        d->left[y] = x;
        d->right[y] = x + 1;
    } else {
        if (x < d->left[y]) d->left[y] = x;
        if (x >= d->right[y]) d->right[y] = x + 1;
    }
}
static void flush_text(unsigned id, struct text_damage *d)
{
    struct window *w = &windows[id];
    unsigned left = w->box.x + inset(), top = w->box.y + inset();
    if (d->full) {
        compose(left, top, width(w), height(w), id);
        d->full = 0;
        d->rows = 0;
    }
    while (d->rows) {
        unsigned r = __builtin_ctzll(d->rows);
        compose(left + d->left[r], top + r, d->right[r] - d->left[r], 1, id);
        d->rows &= d->rows - 1;
    }
}
/* A command can span writes. Interpret parameters as raw bytes, including NUL. */
static void write_byte(unsigned id, unsigned char c, struct text_damage *d)
{
    struct window *w = &windows[id];
    unsigned x = w->col, y = w->row, all = 0;
    if (w->prefix) {
        if (!w->need) {
            w->command = c;
            w->need = parameters(w->prefix, c);
            if (w->need)
                return;
        } else {
            w->args[w->used++] = c;
            if (w->prefix == 0x1b && w->command == 0x20 && w->used == 1 && !c)
                w->need = 7;
            if (w->used < w->need)
                return;
        }
        unsigned prefix = w->prefix;
        w->prefix = w->used = w->need = 0;
        /* Layout, mode and palette changes can repaint or move the window. */
        if (prefix == 0x1b && w->command <= 0x71 && (w->command < 0x32 || w->command > 0x33))
            flush_text(id, d);
        escape(id, prefix, w->command);
        if (prefix != 2 && prefix != 5)
            return;
    } else
        switch (c) {
        case 2:
        case 5:
        case 27:
        case 31:
            w->prefix = c;
            w->need = c == 2 ? 2 : 0;
            return;
        case 1:
            w->col = w->row = 0;
            break;
        case 3:
            w->col = 0;
            erase(w, y, 0);
            all = 1;
            break;
        case 4:
            erase(w, y, x);
            all = 1;
            break;
        case 6:
            w->col++;
            break;
        case 8:
            if (x)
                w->col--;
            else if (y) {
                w->row--;
                w->col = width(w) - 1;
            }
            break;
        case 9:
            if (y)
                w->row--;
            break;
        case 10:
            w->row++;
            break;
        case 11:
            erase(w, y, x);
            for (unsigned r = y + 1; r < WM_ROWS; r++)
                erase(w, r, 0);
            all = 1;
            break;
        case 12:
            clear(w);
            all = 1;
            break;
        case 13:
            w->col = 0;
            break;
        default:
            if (c < 32 || c > 126)
                return;
            w->text[y][x] = cell(w, c);
            w->col++;
        }
    if (w->col >= width(w)) {
        w->col = 0;
        w->row++;
    }
    if (w->row >= height(w)) {
        scroll(w);
        all = 1;
    }
    if (surfaces[id].mode || !shown(id))
        return;
    if (all) d->full = 1;
    if (!d->full) {
        mark(d, x, y);
        if (id == focus && (x != w->col || y != w->row))
            mark(d, w->col, w->row);
    }
}
static void write_bytes(unsigned id, const uint8_t *bytes, unsigned count)
{
    struct text_damage d;
    d.rows = d.full = 0;
    struct surface *g = &surfaces[id];
    while (count) {
        unsigned n = 1;
        if (transfers[id].remaining)
            n = load_bytes(id, bytes, count);
        else if (g->remaining)
            n = block_span(g, bytes, count);
        else
            write_byte(id, *bytes, &d);
        bytes += n;
        count -= n;
    }
    flush_text(id, &d);
}
#include "pointer.h"
static void poll_input(void)
{
    /* Bound work per scheduler poll even under continuous keyboard traffic. */
    for (unsigned n = 0; n < 32; n++) {
        int c = (int)q9a_driver_call(&devices.input, Q9D_READ, 0, 0);
        if (c < 0)
            break;
        /* Function keys are raw input only for the focused graphics surface.
         * Reserve space for the complete sequence before queuing any bytes. */
        if (c >= WM_F1 && c < WM_F1 + 12) {
            static const uint8_t codes[] = {11, 12, 13, 14, 15, 17, 18, 19, 20, 21, 23, 24};
            struct window *w = &windows[focus];
            if (surfaces[focus].mode && (uint8_t)(w->tail - w->head - 1) >= 5) {
                unsigned n = codes[c - WM_F1];
                w->queue[w->head++] = 27;
                w->queue[w->head++] = '[';
                w->queue[w->head++] = '0' + n / 10;
                w->queue[w->head++] = '0' + n % 10;
                w->queue[w->head++] = '~';
            }
            continue;
        }
        if (c >= WM_FIRST) {
            action(c);
            continue;
        }
        struct window *w = &windows[focus];
        uint8_t next = w->head + 1;
        if (next != w->tail) {
            w->queue[w->head] = (uint8_t)c;
            w->head = next;
        }
    }
}
int64_t q9a_driver_dispatch(void *data, uint64_t op, uintptr_t a, uintptr_t b)
{
    (void)data;
    if (op == Q9D_START) {
        if (started)
            return 0;
        if (!a || b != sizeof(devices))
            return -1;
        devices = *(const struct q9a_console_devices *)a;
        if (!devices.input.entry || !devices.output.entry)
            return -1;
        int64_t size = q9a_driver_call(&devices.output, Q9D_GRID, 0, 0);
        if (size <= 0)
            return -1;
        cols = size & 65535;
        rows = size >> 16;
        if (cols > WM_COLS || rows > WM_ROWS || cols < 16 || rows < 8)
            return -1;
        for (unsigned i = 0; i < WM_COUNT; i++) {
            struct window *w = &windows[i];
            order[i] = i;
            reset_palette(w);
            w->pointer = 0xcc01;
            w->fg = 15;
            w->border = 11;
            w->visible = 1;
            clear(w);
        }
        native_cols = cols;
        native_rows = rows;
        started = 1;
        screen_mode(80);
        if (layout != FULL)
            arrange(GRID);
        else
            for (unsigned i = 1; i < WM_COUNT; i++)
                windows[i].hidden = 1;
        return 0;
    }
    if (op == Q9D_STOP)
        return 0;
    if (!started)
        return -1;
    if (op == Q9D_MOUSE) {
        if (!a || b != sizeof(mouse))
            return -225;
        *(struct q9a_mouse_state *)a = mouse;
        return 0;
    }
    if (op == Q9D_GP_LIST)
        return list_buffers((void *)a, b);
    if (op == Q9D_POLL) {
        poll_input();
        poll_mouse(b);
        if (has_blink && a != blink_off) {
            blink_off = a;
            for (unsigned i = 0; i < WM_COUNT; ++i) {
                struct rect b = windows[i].box;
                if (shown(i) && !surfaces[i].mode)
                    compose(b.x, b.y, b.w, b.h, i);
            }
        }
        return 0;
    }
    if (b >= WM_COUNT)
        return -1;
    struct window *w = &windows[b];
    if (op == Q9D_WRITE) {
        uint8_t c = a;
        write_bytes(b, &c, 1);
        sync_pointer();
        return 0;
    }
    if (op == Q9D_WRITE_SPAN) {
        const struct q9a_output_span *s = (const void *)a;
        if (!s || (!s->bytes && s->count)) return -1;
        write_bytes(b, s->bytes, s->count);
        sync_pointer();
        return 0;
    }
    if (op == Q9D_RX_COUNT)
        return (uint8_t)(w->head - w->tail);
    if (op == Q9D_GRID)
        return width(w) | (height(w) << 16);
    if (op == Q9D_READ) {
        if (w->head == w->tail)
            return -1;
        return w->queue[w->tail++];
    }
    return -1;
}
