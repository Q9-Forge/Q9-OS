/* Span renderer for the native video module. Leave the bootstrap console alone. */
#include "../winman/window.h"
#include "q9io_abi.h"
#include "../winman/unicode.h"
enum { FONT_BOOT = 128, FONT_SLOTS = 256 };
extern char font8x8_basic[128][8] __attribute__((visibility("hidden")));
struct drawn {
    uint32_t fg, bg, version;
    uint16_t glyph;
    unsigned char style;
    uint16_t cursor;
};
static struct drawn shadow[WM_ROWS][WM_COLS];
static unsigned grid_cols, grid_rows, cell_width, cell_height, offset_x, offset_y;
static inline void framebuffer_read_barrier(void)
{
#if defined(__x86_64__)
    if (screen.width >= 3840)
        __asm__ volatile("mfence" ::: "memory");
#endif
}
#include "pointer.h"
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
    overlay.width = 0; /* The entire backing surface is cleared below. */
    grid_cols = w;
    grid_rows = h;
    /* Preserve the native grid on large framebuffers and scale glyphs to fit it. */
    cell_width = columns ? (screen.width / 80) * 80 / w : screen.width / w;
    cell_height = screen.height / h;
    offset_x = (screen.width - w * cell_width) / 2;
    offset_y = (screen.height - h * cell_height) / 2;
    for (unsigned y = 0; y < screen.height; y++)
        for (unsigned x = 0; x < screen.width; x++)
            screen.pixels[y * screen.pitch + x] = 0;
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++)
            shadow[y][x] = (struct drawn){.glyph = ' '};
    return w | (h << 16);
}
static uint64_t glyph_row(unsigned glyph, unsigned y, unsigned w, const struct wm_font_view *font)
{
    uint64_t bits = 0;
    /* An older or missing font has no slot for an extended character. */
    if (glyph >= FONT_SLOTS && glyph >= (font->bytes ? font->glyphs : FONT_BOOT))
        glyph = '?';
    if (font->format == 0x85) {
        unsigned index = font->glyphs == 95 ? glyph - 32u : glyph;
        if (index < font->glyphs) {
            unsigned stride = (w + 3) / 4;
            const uint8_t *row = font->bytes + (index * font->height + y) * stride;
            for (unsigned i = 0; i < stride; i++)
                bits |= (uint64_t)row[i] << (8 * i);
            bits &= (UINT64_C(1) << (2 * w)) - 1;
        }
    } else if (glyph < (font->bytes ? font->glyphs : FONT_BOOT)) {
        /* Level 2 rows start with the high bit. The boot font starts with the low bit. */
        unsigned row = font->bytes ? font->bytes[glyph * 8 + y] : (uint8_t)font8x8_basic[glyph][y];
        for (unsigned x = 0; x < w; x++)
            if (row & (font->bytes ? 128u >> x : 1u << x))
                bits |= 3u << (2 * x);
    }
    return bits;
}
/* Draw solid, connected strokes independently of the typeface. */
static uint64_t stroke_row(unsigned glyph, unsigned y, unsigned w, unsigned h)
{
    unsigned middle = h / 2 - 2, center = w / 2 - 1;
    uint64_t full = (UINT64_C(1) << (2 * w)) - 1, bits = 0;
    if ((y < middle + 2 && (glyph & WM_STROKE_N)) || (y >= middle && (glyph & WM_STROKE_S)))
        bits = UINT64_C(15) << (2 * center);
    if (y == middle || y == middle + 1) {
        if (glyph & WM_STROKE_W)
            bits |= full >> (2 * (w - center - 2));
        if (glyph & WM_STROKE_E)
            bits |= full & (full << (2 * center));
    }
    return bits;
}
static uint64_t frame_coverage(struct drawn c, unsigned y)
{
    static const uint8_t icons[][8] = {
        [WM_ICON_ACTIVE]   = {0x00, 0x3e, 0x22, 0x3e, 0x22, 0x22, 0x3e, 0x00},
        [WM_ICON_CLOSE]    = {0x00, 0x22, 0x14, 0x08, 0x14, 0x22, 0x00, 0x00},
        [WM_ICON_PENDING]  = {0x00, 0x00, 0x1c, 0x14, 0x1c, 0x00, 0x00, 0x00},
        [WM_ICON_MINIMIZE] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x3e, 0x00, 0x00},
    };
    uint64_t bits = 0;
    if ((c.style & WM_FRAME_ICON) && c.glyph < sizeof icons / sizeof icons[0] && y - 4 < 8) {
        unsigned row = icons[c.glyph][y - 4];
        for (unsigned x = 0; row; ++x, row >>= 1)
            if (row & 1) bits |= 3u << (2 * x);
    }
    return bits;
}

static uint64_t coverage(struct drawn c, unsigned y, unsigned w, unsigned h, const struct wm_font_view *font)
{
    uint64_t full = (UINT64_C(1) << (2 * w)) - 1;
    if (c.style & WM_FRAME)
        return frame_coverage(c, y);
    int strokes = c.glyph >= WM_STROKES;
    uint64_t bits = strokes ? stroke_row(c.glyph, y, w, h) : glyph_row(c.glyph, y, w, font);
    if ((c.style & WM_BOLD) && !strokes)
        bits |= (bits << 2) & full;
    if (y >= h - (h == 8 ? 1 : 2)) {
        if (c.style & WM_UNDERLINE)
            bits = full;
    }
    if (c.style & WM_CURSOR) {
        unsigned glyph = c.cursor - 1u;
        if ((glyph >= 32 && glyph <= 126) || (font->glyphs != 95 && glyph < font->glyphs)) {
            /* XOR the selected font row over the cell without changing its text. */
            bits ^= glyph_row(glyph, y, w, font);
        } else if (y >= h - (h == 8 ? 1 : 2))
            bits ^= full;
    }
    return bits;
}

/* Mix packed RGB one channel at a time to avoid carries across channels. */
static uint32_t shade(uint32_t fg, uint32_t bg)
{
    uint32_t result = 0;
    for (unsigned shift = 0; shift < 24; shift += 8)
        result |= ((((fg >> shift) & 255) + 2 * ((bg >> shift) & 255) + 1) / 3) << shift;
    return result;
}
/* The title-bar highlight is indexed in frame pixels so clipped redraws
 * keep the same shading while a window moves or resizes. */
static uint32_t chrome_row(uint32_t bg, unsigned y)
{
    if (y == 0) return shade(0xffffff, bg);
    if (y < 5) return shade(0xffffff, shade(0, bg));
    if (y < 8) return shade(shade(0xffffff, bg), bg);
    if (y == 15) return shade(0, shade(0, bg));
    return y < 13 ? bg : shade(0, bg);
}
static inline uint32_t pixel_color(uint32_t rgb)
{
    return screen.rgb_bytes ? __builtin_bswap32(rgb) >> 8 : rgb;
}
static void invalidate_cells(struct wm_clip c)
{
    for (unsigned y = c.y / cell_height; y <= (c.y + c.h - 1) / cell_height; ++y)
        for (unsigned x = c.x / cell_width; x <= (c.x + c.w - 1) / cell_width; ++x)
            shadow[y][x].cursor = UINT16_MAX;
}

static int valid_clip(struct wm_clip c)
{
    unsigned width = grid_cols * cell_width, height = grid_rows * cell_height;
    return c.h && c.x < width && c.y < height && c.w <= width - c.x && c.h <= height - c.y &&
           c.dx < cell_width && c.dy < cell_height;
}

static struct drawn drawn_cell(const struct wm_span *s, struct wm_cell cell)
{
    return (struct drawn){pixel_color(s->palette[cell.attr & 15]),
                         pixel_color(s->background[cell.attr >> 4]), s->font.version,
                         cell.glyph, cell.style, (cell.style & WM_CURSOR) ? s->cursor : 0};
}

/* Map a destination pixel center to a source sample in quarter pixels. */
static unsigned glyph_coordinate(unsigned pixel, unsigned source, unsigned destination)
{
    unsigned coordinate = (2 * pixel + 1) * (2 * source) / destination;
    unsigned last = 4 * (source - 1);
    return coordinate < 2 ? 0 : coordinate - 2 > last ? last : coordinate - 2;
}

static unsigned glyph_alpha(uint64_t upper, uint64_t lower, unsigned x, unsigned y_weight)
{
    unsigned shift = 2 * (x >> 2), wx = x & 3;
    upper >>= shift;
    lower >>= shift;
    unsigned a = (upper & 3) * (4 - wx) + ((upper >> 2) & 3) * wx;
    unsigned b = (lower & 3) * (4 - wx) + ((lower >> 2) & 3) * wx;
    return a * (4 - y_weight) + b * y_weight;
}

static uint32_t blend_glyph(uint32_t fg, uint32_t bg, unsigned alpha)
{
    uint32_t result = 0;
    for (unsigned shift = 0; shift < 24; shift += 8) {
        unsigned a = (fg >> shift) & 255, b = (bg >> shift) & 255;
        result |= ((a * alpha + b * (48 - alpha) + 24) / 48) << shift;
    }
    return result;
}

enum { WM_UPSCALE_LIMIT = 128 };

static int smooth_glyph(unsigned style, unsigned width, unsigned height)
{
    return screen.width >= 3840 && !(style & WM_FRAME) && cell_width <= WM_UPSCALE_LIMIT &&
           cell_width > width && cell_height > height;
}

static void blit_clipped(const struct wm_span *s)
{
    struct wm_clip c = s->clip;
    unsigned top = s->y * cell_height + c.dy;
    unsigned first = top > c.y ? top : c.y;
    unsigned bottom = top + cell_height;
    if (bottom > c.y + c.h)
        bottom = c.y + c.h;
    if (first >= bottom)
        return;
    invalidate_cells((struct wm_clip){c.x, first, c.w, bottom - first, 0, 0});
    uint8_t samples[WM_UPSCALE_LIMIT];
    uint32_t ramp[49], ramp_fg = 0, ramp_bg = UINT32_MAX;
    unsigned sample_width = 0;
    for (unsigned n = 0; n < s->count; n++) {
        unsigned origin = (s->x + n) * cell_width + c.dx;
        unsigned left = origin > c.x ? origin : c.x;
        unsigned right = origin + cell_width;
        if (right > c.x + c.w)
            right = c.x + c.w;
        if (left >= right)
            continue;
        struct wm_cell cell = s->cells[n];
        struct drawn drawn = drawn_cell(s, cell);
        unsigned w = s->font.bytes ? s->font.width : 8;
        unsigned h = s->font.bytes ? s->font.height : 8;
        if (cell.style & WM_FRAME) {
            w = 8;
            h = 16;
        }
        uint32_t colors[] = {drawn.bg, shade(drawn.fg, drawn.bg), shade(drawn.bg, drawn.fg), drawn.fg};
        int smooth = smooth_glyph(cell.style, w, h);
        if (smooth && sample_width != w) {
            for (unsigned x = 0; x < cell_width; ++x)
                samples[x] = glyph_coordinate(x, w, cell_width);
            sample_width = w;
        }
        for (unsigned y = first; y < bottom; ++y) {
            unsigned sample_y = smooth ? glyph_coordinate(y - top, h, cell_height) : 0;
            unsigned source_y = smooth ? sample_y >> 2 : ((y - top + 1) * h - 1) / cell_height;
            uint64_t bits = coverage(drawn, source_y, w, h, &s->font);
            if (cell.style & WM_FRAME_CHROME) {
                unsigned frame_y = ((y - top + 1) * 16 - 1) / cell_height;
                colors[0] = chrome_row(drawn.bg, frame_y);
                colors[1] = shade(drawn.fg, colors[0]);
                colors[2] = shade(colors[0], drawn.fg);
            }
            volatile uint32_t *out = screen.pixels + (offset_y + y) * screen.pitch + offset_x;
            unsigned local = left - origin;
            if (smooth) {
                unsigned weight = sample_y & 3;
                uint64_t lower = weight ? coverage(drawn, source_y + 1, w, h, &s->font) : bits;
                if (bits || lower) {
                    if (ramp_fg != drawn.fg || ramp_bg != colors[0]) {
                        ramp_fg = drawn.fg;
                        ramp_bg = colors[0];
                        for (unsigned a = 0; a <= 48; ++a)
                            ramp[a] = blend_glyph(ramp_fg, ramp_bg, a);
                    }
                    for (unsigned x = left; x < right; ++x)
                        out[x] = ramp[glyph_alpha(bits, lower, samples[x - origin], weight)];
                } else {
                    for (unsigned x = left; x < right; ++x) out[x] = colors[0];
                }
            } else if (!bits) {
                for (unsigned x = left; x < right; ++x) out[x] = colors[0];
            } else if (w == cell_width) {
                bits >>= 2 * local;
                for (unsigned x = left; x < right; ++x, bits >>= 2)
                    out[x] = colors[bits & 3];
            } else {
                unsigned sx = ((local + 1) * w - 1) / cell_width;
                for (unsigned x = left; x < right; ++sx) {
                    unsigned end = origin + (sx + 1) * cell_width / w;
                    if (end > right) end = right;
                    uint32_t color = colors[(bits >> (2 * sx)) & 3];
                    while (x < end) out[x++] = color;
                }
            }
            /* Outline edges are one physical pixel at every font scale. */
            if ((cell.style & WM_FRAME_LEFT) && left == origin)
                out[left] = drawn.fg;
            if ((cell.style & WM_FRAME_RIGHT) && right == origin + cell_width)
                out[right - 1] = drawn.fg;
            if ((cell.style & WM_FRAME_BOTTOM) && y == top + cell_height - 1)
                for (unsigned x = left; x < right; ++x) out[x] = drawn.fg;
        }
    }
}

static int blit_cells(const struct wm_span *s)
{
    if (!s || !s->cells || !s->palette || !s->background || s->y >= grid_rows || s->x >= grid_cols ||
        s->count > grid_cols - s->x)
        return -1;
    if (s->clip.w) {
        if (!valid_clip(s->clip))
            return -1;
        blit_clipped(s);
        return 0;
    }
    if (s->count && (s->cells[0].style & (WM_FRAME | WM_FRAME_CHROME))) {
        struct wm_span frame = *s;
        frame.clip = (struct wm_clip){s->x * cell_width, s->y * cell_height,
                                      s->count * cell_width, cell_height, 0, 0};
        blit_clipped(&frame);
        for (unsigned n = 0; n < s->count; ++n)
            shadow[s->y][s->x + n] = drawn_cell(s, s->cells[n]);
        return 0;
    }
    for (unsigned n = 0; n < s->count; n++) {
        struct wm_cell c = s->cells[n];
        struct drawn *old = &shadow[s->y][s->x + n];
        struct drawn next = drawn_cell(s, c);
        int valid = old->cursor != UINT16_MAX; /* all 256 glyph bytes are valid */
        int same = valid && !((old->style ^ next.style) & (WM_FRAME | WM_FRAME_CHROME)) &&
                    old->version == next.version && old->fg == next.fg && old->bg == next.bg;
        if (same && old->glyph == next.glyph && old->style == next.style && old->cursor == next.cursor)
            continue;
        volatile uint32_t *dst = screen.pixels + (offset_y + s->y * cell_height) * screen.pitch + offset_x +
                                 (s->x + n) * cell_width;
        unsigned w = s->font.bytes ? s->font.width : 8;
        unsigned h = s->font.bytes ? s->font.height : 8;
        if (c.style & WM_FRAME) {
            w = 8;
            h = 16;
        }
        if (smooth_glyph(c.style, w, h)) {
            struct wm_span one = *s;
            one.x += n;
            one.count = 1;
            one.cells += n;
            one.clip = (struct wm_clip){one.x * cell_width, one.y * cell_height,
                                        cell_width, cell_height, 0, 0};
            blit_clipped(&one);
            *old = next;
            continue;
        }
        uint32_t colors[4] = {next.bg, shade(next.fg, next.bg), shade(next.bg, next.fg), next.fg};
        for (unsigned y = 0; y < h; y++) {
            uint64_t bits = coverage(next, y, w, h, &s->font);
            if (!same && cell_width == w && cell_height == h) {
                /* A new palette or a revealed surface replaces the whole row.
                 * Walk the pixels in order without scanning for changed bits. */
                volatile uint32_t *row = dst + y * screen.pitch;
                for (unsigned x = 0; x < w; ++x, bits >>= 2)
                    row[x] = colors[bits & 3];
                continue;
            }
            uint64_t changed = same ? bits ^ coverage(*old, y, w, h, &s->font) : (UINT64_C(1) << (2 * w)) - 1;
            /* Collapse each pair to one dirty bit. Never read video memory. */
            changed = (changed | (changed >> 1)) & UINT64_C(0x5555555555555555);
            while (changed) {
                unsigned shift = __builtin_ctzll(changed), x = shift / 2;
                changed &= changed - 1;
                uint32_t color = colors[(bits >> shift) & 3];
                if (cell_width == w && cell_height == h)
                    dst[y * screen.pitch + x] = color;
                else
                    for (unsigned r = y * cell_height / h; r < (y + 1) * cell_height / h; r++)
                        for (unsigned k = x * cell_width / w; k < (x + 1) * cell_width / w; k++)
                            dst[r * screen.pitch + k] = color;
            }
        }
        *old = next;
    }
    return 0;
}

static uint32_t label_pixel(uint32_t fg, uint32_t bg, unsigned alpha)
{
    uint32_t result = 0;
    for (unsigned shift = 0; shift < 24; shift += 8) {
        unsigned a = (fg >> shift) & 255, b = (bg >> shift) & 255;
        result |= ((a * alpha + b * (12 - alpha) + 6) / 12) << shift;
    }
    return result;
}

/* Sample the console glyph at the output pixel, after drawing the indexed
 * canvas. Two samples per axis retain thin strokes when a pane is small. */
static void raster_labels(const struct wm_raster *s, unsigned vx, unsigned vy, unsigned vw, unsigned vh,
                          struct wm_clip clip)
{
    unsigned source_width = s->source_width ? s->source_width : WM_WIDTH;
    unsigned source_height = s->source_height ? s->source_height : WM_HEIGHT;
    struct wm_font_view font = s->label_font;
    unsigned fw = font.bytes ? font.width : 8, fh = font.bytes ? font.height : 8;
    for (unsigned i = 0; i < s->label_count; ++i) {
        struct wm_label label = s->labels[i];
        unsigned x0 = vx + (label.x * vw + source_width - 1) / source_width;
        unsigned x1 = vx + ((label.x + WM_LABEL_WIDTH) * vw + source_width - 1) / source_width;
        unsigned y0 = vy + (label.y * vh + source_height - 1) / source_height;
        unsigned y1 = vy + ((label.y + WM_LABEL_HEIGHT) * vh + source_height - 1) / source_height;
        unsigned left = x0 > clip.x ? x0 : clip.x, right = x1 < clip.x + clip.w ? x1 : clip.x + clip.w;
        unsigned top = y0 > clip.y ? y0 : clip.y, bottom = y1 < clip.y + clip.h ? y1 : clip.y + clip.h;
        if (left >= right || top >= bottom) continue;
        unsigned w = x1 - x0, h = y1 - y0;
        uint32_t fg = pixel_color(s->palette[label.color]);
        uint8_t samples[WM_UPSCALE_LIMIT];
        int smooth = screen.width >= 3840 && w <= WM_UPSCALE_LIMIT && w > fw && h > fh;
        if (smooth)
            for (unsigned x = left; x < right; ++x)
                samples[x - left] = glyph_coordinate(x - x0, fw, w);
        for (unsigned y = top; y < bottom; ++y) {
            if (smooth) {
                unsigned sample_y = glyph_coordinate(y - y0, fh, h);
                unsigned weight = sample_y & 3;
                uint64_t upper = glyph_row(label.glyph, sample_y >> 2, fw, &font);
                uint64_t lower = weight ? glyph_row(label.glyph, (sample_y >> 2) + 1, fw, &font) : upper;
                if (!(upper | lower)) continue;
                volatile uint32_t *out = screen.pixels + (offset_y + y) * screen.pitch + offset_x;
                for (unsigned x = left; x < right; ++x) {
                    unsigned alpha = glyph_alpha(upper, lower, samples[x - left], weight);
                    if (alpha) out[x] = alpha == 48 ? fg : blend_glyph(fg, out[x], alpha);
                }
                continue;
            }
            unsigned dy = 4 * (y - y0);
            uint64_t upper = glyph_row(label.glyph, (dy + 1) * fh / (4 * h), fw, &font);
            uint64_t lower = glyph_row(label.glyph, (dy + 3) * fh / (4 * h), fw, &font);
            volatile uint32_t *out = screen.pixels + (offset_y + y) * screen.pitch + offset_x;
            for (unsigned x = left; x < right; ++x) {
                unsigned dx = 4 * (x - x0);
                unsigned a = 2 * ((dx + 1) * fw / (4 * w)), b = 2 * ((dx + 3) * fw / (4 * w));
                unsigned alpha = ((upper >> a) & 3) + ((upper >> b) & 3) +
                                 ((lower >> a) & 3) + ((lower >> b) & 3);
                if (alpha) out[x] = alpha == 12 ? fg : label_pixel(fg, out[x], alpha);
            }
        }
    }
}

/* Scale the indexed canvas to the largest centered 4:3 viewport. Only draw the
 * unobscured part of one cell row, using the pitch supplied by firmware. */
static int raster_cells_span(const struct wm_raster *s)
{
    if (!s || !s->pixels || !s->palette || !s->w || !s->h || s->x >= grid_cols || s->y >= grid_rows ||
        s->w > grid_cols - s->x || s->h > grid_rows - s->y || s->row >= s->h || s->left >= s->w ||
        s->count > s->w - s->left || s->trim_right >= cell_width || s->trim_bottom >= cell_height)
        return -1;
    unsigned source_width = s->source_width ? s->source_width : WM_WIDTH;
    unsigned source_height = s->source_height ? s->source_height : WM_HEIGHT;
    unsigned bw = s->w * cell_width - s->trim_right, bh = s->h * cell_height - s->trim_bottom;
    unsigned vw, vh;
    wm_fit_canvas(bw, bh, &vw, &vh);
    unsigned ox = (bw - vw) / 2, oy = (bh - vh) / 2;
    unsigned first = s->left * cell_width, end = first + s->count * cell_width;
    unsigned top = s->row * cell_height, bottom = top + cell_height;
    if (end > bw) end = bw;
    if (bottom > bh) bottom = bh;
    unsigned origin_x = s->x * cell_width + s->clip.dx;
    unsigned origin_y = s->y * cell_height + s->clip.dy;
    if (s->clip.w) {
        struct wm_clip c = s->clip;
        if (!valid_clip(c))
            return -1;
        if (c.x > origin_x + first) first = c.x - origin_x;
        if (c.y > origin_y + top) top = c.y - origin_y;
        if (c.x + c.w <= origin_x || c.y + c.h <= origin_y)
            return 0;
        if (c.x + c.w < origin_x + end) end = c.x + c.w - origin_x;
        if (c.y + c.h < origin_y + bottom) bottom = c.y + c.h - origin_y;
    }
    /* Partial updates leave the letterbox untouched. */
    if (s->x0 || s->y0 || s->x1 != source_width || s->y1 != source_height) {
        unsigned l = ox + (s->x0 * vw + source_width - 1) / source_width;
        unsigned r = ox + (s->x1 * vw + source_width - 1) / source_width;
        unsigned t = oy + (s->y0 * vh + source_height - 1) / source_height;
        unsigned b = oy + (s->y1 * vh + source_height - 1) / source_height;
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
    if (s->clip.w)
        invalidate_cells((struct wm_clip){origin_x + first, origin_y + top, end - first, bottom - top, 0, 0});
    else
        for (unsigned i = 0; i < s->count; ++i)
            shadow[s->y + s->row][s->x + s->left + i].cursor = UINT16_MAX;
    /* Compute the horizontal nearest-neighbor sequence with one quotient
     * and a remainder. Restart at the absolute clip edge, so split spans
     * sample the same columns as a whole frame, even when shrinking. */
    unsigned left = first < ox ? ox : first;
    unsigned right = end > ox + vw ? ox + vw : end;
    unsigned column = (left - ox) * source_width;
    unsigned src0 = column / vw, phase0 = column % vw;
    unsigned step = source_width / vw, remainder = source_width % vw;
    for (unsigned y = top; y < bottom; ++y) {
        volatile uint32_t *dst = screen.pixels + (offset_y + origin_y + y) * screen.pitch +
                                 offset_x + origin_x;
        if (y - oy >= vh || left >= right) {
            for (unsigned x = first; x < end; ++x)
                dst[x] = 0;
            continue;
        }
        const uint8_t *src = s->pixels + ((y - oy) * source_height / vh) * source_width;
        for (unsigned x = first; x < left; ++x) dst[x] = 0;
        unsigned sx = src0, phase = phase0;
        for (unsigned x = left; x < right; ++x) {
            dst[x] = pixel_color(s->palette[src[sx]]);
            sx += step;
            phase += remainder;
            if (phase >= vw) {
                phase -= vw;
                ++sx;
            }
        }
        for (unsigned x = right; x < end; ++x) dst[x] = 0;
    }
    if (s->label_count) {
        framebuffer_read_barrier();
        raster_labels(s, origin_x + ox, origin_y + oy, vw, vh,
                      (struct wm_clip){origin_x + first, origin_y + top, end - first, bottom - top, 0, 0});
    }
    return 0;
}

/* Refresh saved pixels only for spans that actually intersect the pointer. */
static int blit(const struct wm_span *s)
{
    int hit = s && (s->clip.w ? intersects_pointer(s->clip.x, s->clip.y, s->clip.w, s->clip.h) :
                    intersects_pointer(s->x * cell_width, s->y * cell_height,
                                       s->count * cell_width, cell_height));
    if (hit) pointer_pixels(0);
    int result = blit_cells(s);
    if (hit) pointer_pixels(1);
    return result;
}
static int raster(const struct wm_raster *s)
{
    int hit = s && (s->clip.w ? intersects_pointer(s->clip.x, s->clip.y, s->clip.w, s->clip.h) :
                    intersects_pointer((s->x + s->left) * cell_width, (s->y + s->row) * cell_height,
                                       s->count * cell_width, cell_height));
    if (hit) pointer_pixels(0);
    int result = raster_cells_span(s);
    if (hit) pointer_pixels(1);
    return result;
}

static int backdrop(const struct wm_backdrop *image)
{
    const struct wm_clip c = image->clip;
    unsigned width = grid_cols * cell_width, height = grid_rows * cell_height;
    if (!image->rgb || !image->width || !image->height || image->width > 2048 ||
        image->height > 2048 || !c.w || !valid_clip(c)) return -1;
    /* Uniform scaling with a centered crop. Start from absolute grid pixels
     * so disjoint repaint clips sample exactly the same parts of the image. */
    unsigned sw = image->width << 16, sh = image->height << 16;
    unsigned step = sw / width < sh / height ? sw / width : sh / height;
    unsigned start_x = (sw - width * step) / 2 + c.x * step + step / 2;
    unsigned sy = (sh - height * step) / 2 + c.y * step + step / 2;
    int hit = intersects_pointer(c.x, c.y, c.w, c.h);
    if (hit) pointer_pixels(0);
    invalidate_cells(c);
    for (unsigned y = c.y; y < c.y + c.h; ++y, sy += step) {
        const uint8_t *source = image->rgb + 3 * ((sy >> 16) * image->width);
        volatile uint32_t *out = screen.pixels + (offset_y + y) * screen.pitch + offset_x + c.x;
        unsigned sx = start_x;
        for (unsigned x = 0; x < c.w; ++x, sx += step) {
            const uint8_t *p = source + 3 * (sx >> 16);
            out[x] = pixel_color((uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]);
        }
    }
    if (hit) pointer_pixels(1);
    return 0;
}

static int window_backdrop(const struct wm_image_span *run)
{
    const struct wm_span *s = &run->text;
    struct wm_clip c = s->clip, pane = run->pane;
    if (!run->rgb || !run->width || !run->height || run->width > 2048 || run->height > 2048 ||
        !c.w || !valid_clip(c) || !pane.w || !pane.h ||
        c.x < pane.x || c.y < pane.y || c.x+c.w > pane.x+pane.w || c.y+c.h > pane.y+pane.h)
        return -1;
    unsigned top = s->y * cell_height + c.dy;
    if (c.y < top || c.y+c.h > top+cell_height)
        return -1;
    unsigned sw = run->width << 16, sh = run->height << 16;
    unsigned step = sw/pane.w < sh/pane.h ? sw/pane.w : sh/pane.h;
    unsigned sx0 = (sw - pane.w*step)/2 + (c.x-pane.x)*step + step/2;
    unsigned sy0 = (sh - pane.h*step)/2 + (c.y-pane.y)*step + step/2;
    unsigned fw = s->font.bytes ? s->font.width : 8;
    unsigned fh = s->font.bytes ? s->font.height : 8;
    int hit = intersects_pointer(c.x, c.y, c.w, c.h);
    if (hit) pointer_pixels(0);
    invalidate_cells(c);
    for (unsigned n = 0; n < s->count; ++n) {
        unsigned origin = (s->x+n)*cell_width + c.dx;
        unsigned left = origin > c.x ? origin : c.x;
        unsigned right = origin+cell_width < c.x+c.w ? origin+cell_width : c.x+c.w;
        if (left >= right) continue;
        struct drawn cell = drawn_cell(s, s->cells[n]);
        unsigned sy = sy0;
        for (unsigned y = c.y; y < c.y+c.h; ++y, sy += step) {
            const uint8_t *source = run->rgb + 3*(sy >> 16)*run->width;
            volatile uint32_t *out = screen.pixels + (offset_y+y)*screen.pitch + offset_x;
            unsigned sx = sx0 + (left-c.x)*step;
            unsigned gy = ((y-top+1)*fh-1)/cell_height;
            uint64_t bits = coverage(cell, gy, fw, fh, &s->font);
            for (unsigned x = left; x < right; ++x, sx += step) {
                const uint8_t *p = source + 3*(sx >> 16);
                uint32_t bg = shade(pixel_color((uint32_t)p[0]<<16 | (uint32_t)p[1]<<8 | p[2]), cell.bg);
                unsigned gx = ((x-origin+1)*fw-1)/cell_width;
                out[x] = blend_glyph(cell.fg, bg, 16*((bits >> (2*gx)) & 3));
            }
        }
    }
    if (hit) pointer_pixels(1);
    return 0;
}

/* Common framebuffer operations. Platform setup and input stay in the binding. */
static inline int64_t wm_display_op(uint64_t op, uintptr_t a, uintptr_t b)
{
    switch (op) {
    case Q9D_DISPLAY_INFO:
        if (!screen.pixels || !a || b != sizeof(struct q9a_display_info)) return -208;
        *(struct q9a_display_info *)a =
            (struct q9a_display_info){screen.width, screen.height, cell_width, cell_height};
        return 0;
    case Q9D_GRID: return grid(a);
    case Q9D_VIEWPORT: return (cell_height << 16) | cell_width;
    case Q9D_BLIT: return a && b == sizeof(struct wm_span) ? blit((void *)a) : -1;
    case Q9D_RASTER: return a && b == sizeof(struct wm_raster) ? raster((void *)a) : -1;
    case Q9D_WINDOW_BACKDROP: return a && b == sizeof(struct wm_image_span) ? window_backdrop((void *)a) : -1;
    case Q9D_BACKDROP: return a && b == sizeof(struct wm_backdrop) ? backdrop((void *)a) : -1;
    case Q9D_POINTER: return a && b == sizeof(struct wm_pointer) ? set_pointer((void *)a) : -1;
    default: return -1;
    }
}
