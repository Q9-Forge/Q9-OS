/* Level 2 block transfers. Text coordinates count cells including attributes.
 * Graphics coordinates count indexed pixels. Group FF is private to OWSet. */
static unsigned logic_color(unsigned op, unsigned old, unsigned value)
{
    return op == 1 ? old & value : op == 2 ? old | value : op == 3 ? old ^ value : value;
}
static int transfer_rect(struct window *w, struct surface *g, unsigned key, struct rect r, int get)
{
    struct buffer *b = lookup(key);
    unsigned format = g ? 0x88 : 0x87;
    if (!get) {
        if (!b || (b->format != format && !(g && b->format == 8)))
            return 0;
        r.w = b->width;
        r.h = b->height;
    }
    if (!r.w || !r.h || r.x + r.w > (g ? surface_width(g) : WM_COLS) ||
        r.y + r.h > (g ? surface_height(g) : WM_ROWS))
        return 0;
    if (get) {
        unsigned size = r.w * r.h * (g ? 1 : sizeof(struct wm_cell));
        if (!b)
            b = reserve(key, size);
        if (!b || b->capacity < size)
            return 0;
        b->width = r.w;
        b->height = r.h;
        b->format = format;
        b->version = generation();
    }
    uint8_t *p = b->bytes;
    for (unsigned y = r.y; y < r.y + r.h; ++y)
        for (unsigned x = r.x; x < r.x + r.w; ++x) {
            if (g) {
                uint8_t *pixel = &g->back[y * surface_width(g) + x];
                if (get)
                    *p++ = *pixel;
                else if (b->format == 8) {
                    unsigned i = x-r.x;
                    unsigned packed = p[(y-r.y)*((r.w+1)/2) + i/2];
                    *pixel = logic_color(w->logic, *pixel, (i & 1) ? packed & 15 : packed >> 4);
                } else {
                    *pixel = key >> 8 == 255 ? *p : logic_color(w->logic, *pixel, *p);
                    ++p;
                }
            } else {
                struct wm_cell *c = &w->text[y][x];
                if (get) {
                    *p++ = c->glyph;
                    *p++ = c->glyph >> 8;
                    *p++ = c->attr;
                    *p++ = c->style;
                } else {
                    c->glyph = p[0] | p[1] << 8;
                    p += 2;
                    c->attr = *p++;
                    c->style = *p++;
                }
            }
        }
    return 1;
}
static int pixel_x(const struct window *w, int x);
static void block_command(unsigned id, unsigned code, const uint8_t *a)
{
    struct window *w = &windows[id];
    struct surface *g = surfaces[id].mode ? &surfaces[id] : 0;
    struct rect r = {word(a + 2), word(a + 4), 0, 0};
    unsigned key = word(a);
    int get = code == 0x2c;
    if (!a[0] || !a[1] || a[0] == 255)
        return;
    if (get) {
        r.w = word(a + 6);
        r.h = word(a + 8);
    } else {
        struct buffer *b = lookup(key);
        if (!b)
            return;
        r.w = b->width;
        r.h = b->height;
    }
    if (g) {
        struct rect clip = viewport(g);
        r.x = pixel_x(w, r.x);
        if (get && r.w)
            r.w = 1 + pixel_x(w, r.w - 1);
        if (r.x + r.w > clip.w || r.y + r.h > clip.h)
            return;
        r.x += clip.x;
        r.y += clip.y;
    } else {
        if (r.x + r.w > width(w) || r.y + r.h > height(w))
            return;
        r.x += w->area.x;
        r.y += w->area.y;
    }
    if (!transfer_rect(w, g, key, r, get) || get)
        return;
    if (g) {
        dirty_rect(g, r.x, r.y, r.w, r.h);
        present(id);
    } else if (shown(id))
        compose(w->box.x + inset() + r.x, w->box.y + inset() + r.y, r.w, r.h, id);
}
static void reset_area(struct window *w)
{
    while (w->depth) {
        unsigned key = w->overlays[--w->depth].key;
        if (key)
            kill_buffer(key);
    }
    w->area = (struct rect){0};
    surfaces[w-windows].clip = (struct rect){0};
}
static struct rect pixel_area(const struct window *w, struct rect cells)
{
    if (!cells.w)
        return (struct rect){0};
    unsigned step = w->screen == 5 || w->screen == 7 ? 4 : 8;
    return (struct rect){cells.x*step, cells.y*8, cells.w*step, cells.h*8};
}
static void area_command(unsigned id, unsigned code, const uint8_t *a)
{
    struct window *w = &windows[id];
    struct surface *g = surfaces[id].mode ? &surfaces[id] : 0;
    if (code == 0x23) {
        if (!w->depth)
            return;
        const __typeof__(w->overlays[0]) *o = &w->overlays[--w->depth];
        if (o->key) {
            struct rect saved = g ? pixel_area(w, o->box) : o->box;
            transfer_rect(w, g, o->key, saved, 0);
            if (g)
                dirty_rect(g, saved.x, saved.y, saved.w, saved.h);
            kill_buffer(o->key);
        }
        w->area = o->area;
        w->pending = w->top = w->bottom = 0;
        w->col = o->col;
        w->row = o->row;
        w->fg = o->fg;
        w->bg = o->bg;
        w->style = o->style;
        w->reverse = o->reverse;
        w->text_x = o->text_x;
        w->pen_x = o->pen_x;
        w->pen_y = o->pen_y;
        w->logic = o->logic;
        w->scale = o->scale;
        w->pattern = o->pattern;
        w->transparent = o->transparent;
        w->proportional = o->proportional;
        w->font = o->font;
        w->pointer = o->pointer;
        w->visible = o->visible;
        w->cursor = o->cursor;
        w->cursor_ms = o->cursor_ms;
        restart_cursor(id);
        if (g) {
            g->clip = pixel_area(w, w->area);
            present(id);
        }
        return;
    }
    int overlay = code == 0x22;
    const uint8_t *p = a + overlay;
    struct rect r = {p[0], p[1], p[2], p[3]};
    struct rect parent = w->depth ? w->overlays[w->depth - 1].box :
        (struct rect){0, 0, w->box.w - 2 * inset(), w->box.h - 2 * inset()};
    if (!r.w || !r.h || r.x + r.w > parent.w || r.y + r.h > parent.h)
        return;
    r.x += parent.x;
    r.y += parent.y;
    struct rect region = g ? pixel_area(w, r) : r;
    if (g && (region.x + region.w > surface_width(g) || region.y + region.h > surface_height(g)))
        return;
    if (overlay) {
        if (w->depth >= 8 || *a > 1 || p[4] > 15 || p[5] > 15)
            return;
        unsigned key = *a ? 0xff01 + id * 8 + w->depth : 0;
        if (key && !transfer_rect(w, g, key, region, 1))
            return;
        w->overlays[w->depth++] = (__typeof__(w->overlays[0])){
            w->area, r, w->col, w->row, w->fg, w->bg, w->style, w->reverse, key,
            w->text_x, w->logic, w->scale, w->pattern, w->transparent, w->proportional,
            w->font, w->pointer, w->visible, w->cursor, w->cursor_ms, w->pen_x, w->pen_y};
        w->logic = w->pattern = 0;
        w->fg = p[4];
        w->bg = p[5];
        w->style = w->reverse = 0;
    }
    w->area = r;
    w->pending = w->top = w->bottom = 0;
    w->text_x = w->col = w->row = 0;
    w->pen_x = w->pen_y = 0;
    if (g) {
        g->clip = region;
        if (overlay && *a) {
            fill_view(g, w->bg);
            present(id);
        }
    } else if (overlay && *a)
        clear(w);
}

/* CoWin keeps the draw pointer in logical coordinates. Only SetDP and
 * LineM (and their relative forms) move it. */
static int pixel_x(const struct window *w, int x)
{
    return w->scale || w->screen == 5 || w->screen == 7 ? x >> 1 : x;
}
static void ink(struct window *w, struct surface *g, unsigned x, unsigned y)
{
    struct rect r = viewport(g);
    if (x >= r.w || y >= r.h)
        return;
    unsigned color = w->fg;
    struct buffer *tile = w->pattern ? lookup(w->pattern) : 0;
    if (tile && tile->format == 0x88)
        color = tile->bytes[y % tile->height * tile->width + x % tile->width];
    plot(g, x, y, logic_color(w->logic, g->back[(r.y+y)*surface_width(g)+r.x+x], color));
}
static int in_arc(const uint8_t *a, int x, int y)
{
    int sx = (int16_t)word(a+4), sy = (int16_t)word(a+6);
    int ex = (int16_t)word(a+8), ey = (int16_t)word(a+10);
    int start = sx*y - sy*x, end = x*ey - y*ex;
    return (int64_t)sx*ey - (int64_t)sy*ex >= 0 ? start >= 0 && end >= 0 : start >= 0 || end >= 0;
}
static void oval(struct window *w, struct surface *g, int x, int y, unsigned code, const uint8_t *a)
{
    int rx = pixel_x(w, word(a)), ry = code == 0x50 || code == 0x53 ? word(a) : word(a+2);
    if (rx > 640 || ry > 400)
        return;
    /* Visit each pixel once so XOR also works on the axes and at corners. */
    int64_t xx = rx*rx, yy = ry*ry, limit = xx*yy;
    for (int j = -ry; j <= ry; ++j) {
        if ((unsigned)(y+j) >= surface_height(g))
            continue;
        int v = j < 0 ? -j : j;
        for (int i = -rx; i <= rx; ++i) {
            int u = i < 0 ? -i : i;
            int64_t d = u*u*yy + v*v*xx;
            if (d > limit || (code < 0x53 && d+(2*u+1)*yy <= limit && d+(2*v+1)*xx <= limit && (rx || ry)))
                continue;
            if (code != 0x52 || in_arc(a, i, j))
                ink(w, g, x+i, y+j);
        }
    }
}
static void level2_draw(unsigned id, unsigned code, const uint8_t *a)
{
    struct window *w = &windows[id];
    struct surface *g = &surfaces[id];
    if (!g->mode || code == 0x4c || code == 0x4d)
        return;
    int x = pixel_x(w, w->pen_x), y = w->pen_y;
    if (code >= 0x50)
        oval(w, g, x, y, code, a);
    else if (code == 0x4f) {
        struct rect r = viewport(g);
        if ((unsigned)x < r.w && (unsigned)y < r.h)
            flood(g, x, y, logic_color(w->logic, g->back[(r.y+y)*surface_width(g)+r.x+x], w->fg), &devices);
    } else {
        int u = (int16_t)word(a), v = (int16_t)word(a+2);
        if (code & 1) {
            u = (int16_t)(u + w->pen_x);
            v = (int16_t)(v + w->pen_y);
        }
        code &= ~1u;
        if (code == 0x40 || code == 0x46) {
            w->pen_x = u;
            w->pen_y = v;
        }
        u = pixel_x(w, u);
        if (code == 0x42)
            ink(w, g, u, v);
        else if (code == 0x44 || code == 0x46) {
            int dx = u>x ? u-x : x-u, dy = v>y ? y-v : v-y, err = dx+dy;
            for (;;) {
                ink(w, g, x, y);
                if (x == u && y == v) break;
                int e = 2*err;
                if (e >= dy) { err += dy; x += x<u ? 1 : -1; }
                if (e <= dx) { err += dx; y += y<v ? 1 : -1; }
            }
        } else if (code == 0x48 || code == 0x4a) {
            int l = x<u ? x : u, r = x<u ? u : x, t = y<v ? y : v, b = y<v ? v : y;
            for (int j = t<0 ? 0 : t; j<=b && j<(int)surface_height(g); j++)
                for (int i = l<0 ? 0 : l; i<=r && i<(int)surface_width(g); i++)
                    if (code == 0x4a || i==l || i==r || j==t || j==b)
                        ink(w, g, i, j);
        }
    }
    present(id);
}

/* Candidates use pixels once the display has reported its cell metrics. */
static int overlaps_protected(unsigned id, struct rect b)
{
    for (unsigned i = 0; i < WM_COUNT; i++) {
        if (i == id || !windows[i].protect || !shown(i))
            continue;
        struct rect a = cw && ch ? window_pixels(&windows[i]) : windows[i].box;
        if (a.x < b.x+b.w && b.x < a.x+a.w && a.y < b.y+b.h && b.y < a.y+a.h)
            return 1;
    }
    return 0;
}

/* Text in a Level 2 graphics window writes to the indexed image. Keep
 * Q9's explicit back-buffer mode independent of these immediate writes. */
static void graphics_character(struct window *w, struct surface *g, unsigned c, unsigned col, unsigned row)
{
    unsigned step = w->screen == 5 || w->screen == 7 ? 4 : 8;
    struct rect r = viewport(g);
    unsigned x = w->text_x, y = row * 8;
    unsigned fg = w->reverse ? w->bg : w->fg, bg = w->reverse ? w->fg : w->bg;
    if (c >= 32 && c <= 126) {
        struct wm_font_view font = font_view(w->font);
        unsigned bits[8], mask = 0;
        for (unsigned j = 0; j < 8; j++) {
            unsigned value = (uint8_t)wm_font[c][j];
            if (font.format == 5) {
                unsigned raw = font.bytes[c*8+j];
                value = 0;
                for (unsigned i = 0; i < 8; i++)
                    value |= ((raw >> (7-i)) & 1) << i;
            }
            if (w->style & WM_BOLD)
                value |= value << 1;
            bits[j] = value & 255;
            mask |= bits[j];
        }
        unsigned start = 0, end = 8;
        if (w->proportional) {
            if (mask) {
                while (!(mask & (1u << start))) ++start;
                while (!(mask & (1u << (end-1)))) --end;
                if (end < 8) end++;
            } else end = 4;
        }
        unsigned stride = 8 / step;
        for (unsigned j = 0; j < 8; j++)
            for (unsigned i = start; i < end; i += stride) {
                unsigned set = bits[j] & ((stride == 1 ? 1u : 3u) << i);
                if (j == 7 && (w->style & WM_UNDERLINE)) set = 1;
                if (set || !w->transparent)
                    plot(g, x+(i-start)/stride, y+j, set ? fg : bg);
            }
        w->text_x += (end-start+stride-1)/stride;
        w->col = w->text_x / step;
        if (w->text_x >= r.w)
            w->text_x = 0;
    } else {
        if (c == 3 || c == 4 || c == 11 || c == 12) {
            unsigned first = c == 12 ? 0 : y;
            unsigned last = c == 3 || c == 4 ? y+8 : surface_height(g);
            for (unsigned j = first; j < last; j++)
                for (unsigned i = (c == 4 || c == 11) && j < y+8 ? x : 0; i < surface_width(g); i++)
                    plot(g, i, j, bg);
        }
        if (col != w->col || c == 1 || c == 3 || c == 12 || c == 13)
            w->text_x = w->col * step;
    }
    if (w->row >= height(w) || (w->col >= width(w) && row+1 == height(w))) {
        unsigned bottom = height(w)*8;
        if (bottom > r.h) bottom = r.h;
        copy_rect(g, 0, 8, r.w, bottom-8, 0, 0);
        for (unsigned j = bottom-8; j < bottom; j++)
            for (unsigned i = 0; i < r.w; ++i)
                plot(g, i, j, bg);
    }
}
