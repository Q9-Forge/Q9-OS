/* Span renderer for the native video module. Leave the bootstrap console alone. */
#include "../winman/window.h"
extern char font8x8_basic[128][8] __attribute__((visibility("hidden")));
struct drawn {
    uint32_t fg, bg;
    unsigned char glyph, style;
};
static struct drawn shadow[WM_ROWS][WM_COLS];
static unsigned grid_cols, grid_rows, cell_width, cell_height, offset_x, offset_y;
static int64_t grid(unsigned columns)
{
    if (!screen.pixels || (columns && columns != 40 && columns != 80))
        return -1;
    unsigned w = columns ? columns : screen.width / 8;
    unsigned h = columns ? 24 : screen.height / 16;
    if (w > WM_COLS)
        w = WM_COLS;
    if (h > WM_ROWS)
        h = WM_ROWS;
    if (grid_cols == w && grid_rows == h)
        return w | (h << 16);
    if (!grid_cols)
        q9_fb_cursor(&screen, 0);
    grid_cols = w;
    grid_rows = h;
    cell_width = columns ? (screen.width / 80) * 80 / w : 8;
    cell_height = columns ? screen.height / h : 16;
    offset_x = (screen.width - w * cell_width) / 2;
    offset_y = (screen.height - h * cell_height) / 2;
    for (unsigned y = 0; y < screen.height; y++)
        for (unsigned x = 0; x < screen.width; x++)
            screen.pixels[y * screen.pitch + x] = 0;
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++)
            shadow[y][x] = (struct drawn){0, 0, ' ', 0};
    return w | (h << 16);
}
static unsigned mask(struct drawn c, unsigned y)
{
    /* At 8x16, use two pixels in both axes. Overlap at the elbow so
     * corners join without extending beyond the outside of the frame. */
    if (c.style & (WM_LINE_N | WM_LINE_S | WM_LINE_W | WM_LINE_E)) {
        unsigned bits = 0;
        if ((y <= 3 && (c.style & WM_LINE_N)) || (y >= 3 && (c.style & WM_LINE_S)))
            bits = 0x18;
        if (y == 3) {
            if (c.style & WM_LINE_W)
                bits |= 0x1f;
            if (c.style & WM_LINE_E)
                bits |= 0xf8;
        }
        return bits;
    }
    unsigned bits = (unsigned char)font8x8_basic[c.glyph][y];
    if (y == 7 && (c.style & WM_UNDERLINE))
        bits = 255;
    if (y == 7 && (c.style & WM_CURSOR))
        bits ^= 255;
    return bits;
}
static inline uint32_t pixel_color(uint32_t rgb)
{
    return screen.rgb_bytes ? __builtin_bswap32(rgb) >> 8 : rgb;
}
static int blit(const struct wm_span *s)
{
    if (!s || !s->cells || !s->palette || s->y >= grid_rows || s->x >= grid_cols ||
        s->count > grid_cols - s->x)
        return -1;
    for (unsigned n = 0; n < s->count; n++) {
        struct wm_cell c = s->cells[n];
        if (c.glyph >= 128)
            return -1;
        struct drawn *old = &shadow[s->y][s->x + n];
        struct drawn next = {pixel_color(s->palette[c.attr & 15]), pixel_color(s->palette[c.attr >> 4]),
                             c.glyph, c.style};
        int valid = old->glyph < 128;
        int same = valid && old->fg == next.fg && old->bg == next.bg;
        if (same && old->glyph == next.glyph && old->style == next.style)
            continue;
        volatile uint32_t *dst = screen.pixels + (offset_y + s->y * cell_height) * screen.pitch + offset_x +
                                 (s->x + n) * cell_width;
        for (unsigned y = 0; y < 8; y++) {
            unsigned bits = mask(next, y), before = valid ? mask(*old, y) : 0;
            unsigned changed = same ? bits ^ before : 255;
            while (changed) {
                unsigned x = __builtin_ctz(changed);
                changed &= changed - 1;
                uint32_t color = (bits >> x) & 1 ? next.fg : next.bg;
                if (valid && !same && color == (((before >> x) & 1) ? old->fg : old->bg))
                    continue;
                for (unsigned r = y * cell_height / 8; r < (y + 1) * cell_height / 8; r++)
                    for (unsigned k = x * cell_width / 8; k < (x + 1) * cell_width / 8; k++)
                        dst[r * screen.pitch + k] = color;
            }
        }
        *old = next;
    }
    return 0;
}

/* Scale 320x200 to the largest centered 4:3 viewport. Only draw the
 * unobscured part of one cell row, using the pitch supplied by firmware. */
static int raster(const struct wm_raster *s)
{
    if (!s || !s->pixels || !s->palette || !s->w || !s->h || s->x >= grid_cols || s->y >= grid_rows ||
        s->w > grid_cols - s->x || s->h > grid_rows - s->y || s->row >= s->h || s->left >= s->w ||
        s->count > s->w - s->left)
        return -1;
    unsigned bw = s->w * cell_width, bh = s->h * cell_height;
    unsigned vw = bw * 3 > bh * 4 ? bh * 4 / 3 : bw;
    unsigned vh = bh * 4 > bw * 3 ? bw * 3 / 4 : bh;
    unsigned ox = (bw - vw) / 2, oy = (bh - vh) / 2;
    unsigned first = s->left * cell_width, end = first + s->count * cell_width;
    unsigned top = s->row * cell_height, bottom = top + cell_height;
    /* Partial updates leave the letterbox untouched. */
    if (s->x0 || s->y0 || s->x1 != WM_WIDTH || s->y1 != WM_HEIGHT) {
        unsigned l = ox + (s->x0 * vw + WM_WIDTH - 1) / WM_WIDTH;
        unsigned r = ox + (s->x1 * vw + WM_WIDTH - 1) / WM_WIDTH;
        unsigned t = oy + (s->y0 * vh + WM_HEIGHT - 1) / WM_HEIGHT;
        unsigned b = oy + (s->y1 * vh + WM_HEIGHT - 1) / WM_HEIGHT;
        if (first < l)
            first = l;
        if (end > r)
            end = r;
        if (top < t)
            top = t;
        if (bottom > b)
            bottom = b;
    }
    if (first >= end || top >= bottom)
        return 0;
    for (unsigned i = 0; i < s->count; ++i)
        shadow[s->y + s->row][s->x + s->left + i].glyph = 255;
    for (unsigned y = top; y < bottom; ++y) {
        volatile uint32_t *dst = screen.pixels + (offset_y + s->y * cell_height + y) * screen.pitch +
                                 offset_x + s->x * cell_width;
        if (y - oy >= vh) {
            for (unsigned x = first; x < end; ++x)
                dst[x] = 0;
            continue;
        }
        const uint8_t *src = s->pixels + ((y - oy) * WM_HEIGHT / vh) * WM_WIDTH;
        for (unsigned x = first; x < end; ++x)
            dst[x] = x - ox < vw ? pixel_color(s->palette[src[(x - ox) * WM_WIDTH / vw]]) : 0;
    }
    return 0;
}
