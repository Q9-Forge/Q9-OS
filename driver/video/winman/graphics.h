/* WINMAN indexed drawing. Keep the last presented frame stable during redraws. */
#define font8x8_basic wm_font
#include "../common/font8x8_basic.h"
#undef font8x8_basic
struct rect { unsigned x, y, w, h; };
struct surface {
    struct rect clip;
    unsigned mode, x0, y0, x1, y1;
    unsigned remaining, pos, stride;
    uint16_t start, key; /* 256 selects an opaque upload. */
    uint32_t colors[256], palette[256];
    uint8_t *back, *front, *wide_pixels;
    uint8_t standard[2 * WM_WIDTH * WM_HEIGHT];
    unsigned pending_labels, label_count;
    struct wm_label label_back[WM_LABEL_CAPACITY], labels[WM_LABEL_CAPACITY];
};
static struct surface surfaces[WM_COUNT];

static unsigned surface_width(const struct surface *s)
{
    return s->mode == 3 ? WM_WIDE_WIDTH : WM_WIDTH;
}
static unsigned surface_height(const struct surface *s)
{
    return s->mode == 3 ? WM_WIDE_HEIGHT : WM_HEIGHT;
}

/* Drawing coordinates are local to the active working area.
 * Dirty bounds and both frame buffers always use surface coordinates. */
static struct rect viewport(const struct surface *s)
{
    return s->clip.w ? s->clip : (struct rect){0, 0, surface_width(s), surface_height(s)};
}
static void dirty_all(struct surface *s)
{
    s->x0 = s->y0 = 0;
    s->x1 = surface_width(s);
    s->y1 = surface_height(s);
}
static void canvas_label(struct surface *s, const uint8_t *args)
{
    unsigned x = 256u * args[0] + args[1], y = args[2];
    if (s->clip.w || x + WM_LABEL_WIDTH > surface_width(s) || y + WM_LABEL_HEIGHT > surface_height(s) ||
        args[3] < 32 || args[3] >= 127 || s->pending_labels == WM_LABEL_CAPACITY)
        return;
    unsigned color = s->mode == 1 ? args[4] & 15 : args[4];
    s->label_back[s->pending_labels++] = (struct wm_label){x, y, args[3], color};
    dirty_all(s);
}
static void dirty_rect(struct surface *s, unsigned x, unsigned y, unsigned w, unsigned h)
{
    if (x < s->x0) s->x0 = x;
    if (y < s->y0) s->y0 = y;
    if (x + w > s->x1) s->x1 = x + w;
    if (y + h > s->y1) s->y1 = y + h;
}
/* Both ends refer to the pending frame. Traverse overlapping rows and
 * columns in memmove order without allocating a temporary rectangle. */
static void copy_rect(struct surface *s, unsigned x, unsigned y, unsigned w, unsigned h,
                      unsigned dx, unsigned dy)
{
    struct rect r = viewport(s);
    if (!w || !h || w > surface_width(s) || h > surface_height(s) || x >= r.w || dx >= r.w ||
        y >= r.h || dy >= r.h || (x == dx && y == dy))
        return;
    unsigned maxw = r.w - (x > dx ? x : dx);
    unsigned maxh = r.h - (y > dy ? y : dy);
    x += r.x;
    dx += r.x;
    y += r.y;
    dy += r.y;
    if (w > maxw) w = maxw;
    if (h > maxh) h = maxh;
    for (unsigned i = 0; i < h; ++i) {
        unsigned row = dy > y ? h - 1 - i : i;
        const uint8_t *src = s->back + (y + row) * surface_width(s) + x;
        uint8_t *dst = s->back + (dy + row) * surface_width(s) + dx;
        if (y == dy && dx > x) {
            for (unsigned j = w; j; --j) dst[j - 1] = src[j - 1];
        } else {
            for (unsigned j = 0; j < w; ++j) dst[j] = src[j];
        }
    }
    dirty_rect(s, dx, dy, w, h);
}
static void plot(struct surface *s, unsigned x, unsigned y, unsigned color)
{
    struct rect r = viewport(s);
    if (x >= r.w || y >= r.h)
        return;
    x += r.x;
    y += r.y;
    s->back[y * surface_width(s) + x] = color;
    dirty_rect(s, x, y, 1, 1);
}
static void segment(struct surface *s, int x, int y, int u, int v, unsigned color)
{
    int dx = u > x ? u - x : x - u, dy = v > y ? y - v : v - y;
    int sx = x < u ? 1 : -1, sy = y < v ? 1 : -1, err = dx + dy;
    for (;;) {
        plot(s, x, y, color);
        if (x == u && y == v)
            break;
        int e = 2 * err;
        if (e >= dy) {
            err += dy;
            x += sx;
        }
        if (e <= dx) {
            err += dx;
            y += sy;
        }
    }
}
static void circle(struct surface *s, int x, int y, int r, unsigned color)
{
    int j = 0, e = 1 - r;
    while (r >= j) {
        for (int a = -1; a <= 1; a += 2)
            for (int b = -1; b <= 1; b += 2) {
                plot(s, x + a * r, y + b * j, color);
                plot(s, x + a * j, y + b * r, color);
            }
        ++j;
        if (e < 0)
            e += 2 * j + 1;
        else {
            --r;
            e += 2 * (j - r) + 1;
        }
    }
}
/* A pixel is recolored when queued, so each can enter the queue only once.
 * Driver dispatch is serialized. No recursive fill on the kernel stack. */
static void flood_pixels(struct surface *s, unsigned x, unsigned y, unsigned color, uint32_t *queue)
{
    struct rect r = viewport(s);
    if (x >= r.w || y >= r.h)
        return;
    x += r.x;
    y += r.y;
    unsigned first = 0, last = 0, seed = y * surface_width(s) + x, old = s->back[seed];
    if (color == old)
        return;
    queue[last++] = seed;
    s->back[seed] = color;
    while (first < last) {
        unsigned n = queue[first++], col = n % surface_width(s);
        unsigned row = n / surface_width(s);
        unsigned next[] = {col > r.x ? n - 1 : n, col + 1 < r.x + r.w ? n + 1 : n,
                           row > r.y ? n - surface_width(s) : n, row + 1 < r.y + r.h ? n + surface_width(s) : n};
        for (unsigned i = 0; i < 4; ++i) {
            unsigned k = next[i];
            if (k < surface_width(s) * surface_height(s) && s->back[k] == old) {
                s->back[k] = color;
                queue[last++] = k;
            }
        }
    }
    dirty_rect(s, r.x, r.y, r.w, r.h);
}
static void flood(struct surface *s, unsigned x, unsigned y, unsigned color,
                  const struct q9a_console_devices *devices)
{
    static uint32_t standard_queue[WM_WIDTH * WM_HEIGHT];
    if (s->mode != 3) {
        flood_pixels(s, x, y, color, standard_queue);
    } else {
        size_t size = WM_WIDE_WIDTH * WM_WIDE_HEIGHT * sizeof(uint32_t);
        uint32_t *queue = devices->allocate(size);
        if (queue) {
            flood_pixels(s, x, y, color, queue);
            devices->release(queue, size);
        }
    }
}
static void fill_view(struct surface *s, unsigned color)
{
    struct rect r = viewport(s);
    for (unsigned j = 0; j < r.h; ++j)
        for (unsigned i = 0; i < r.w; ++i)
            s->back[(r.y+j)*surface_width(s)+r.x+i] = color;
    dirty_rect(s, r.x, r.y, r.w, r.h);
}
static unsigned gfx_length(unsigned code)
{
    switch (code) {
    case 0x71:
    case 0x73:
        return 1;
    case 0x72:
    case 0x74:
    case 0x7c:
        return 4;
    case 0x75:
    case 0x76:
    case 0x77:
    case 0x7e:
        return 7;
    case 0x7d:
        return 9;
    case 0x78:
    case 0x7b:
        return 5;
    case 0x79:
        return 6;
    default:
        return 0;
    }
}
static unsigned index_color(struct surface *s, unsigned c)
{
    return s->mode == 1 ? c & 15 : c;
}
/* Consume up to one source row. Clipped pixels still belong to the block,
 * even when they look like escape sequences. */
static unsigned block_span(struct surface *s, const uint8_t *bytes, unsigned count)
{
    unsigned offset = s->pos % s->stride, y = s->pos / s->stride;
    unsigned x = s->start + offset, n = s->stride - offset;
    if (n > count) n = count;
    struct rect r = viewport(s);
    if (y < r.h && x < r.w) {
        unsigned end = r.x + (x + n < r.w ? x + n : r.w);
        x += r.x;
        y += r.y;
        uint8_t *dst = s->back + y * surface_width(s) + x;
        unsigned mask = s->mode == 1 ? 15 : 255;
        if (s->key == 256) {
            for (unsigned i = 0; i < end - x; i++) dst[i] = bytes[i] & mask;
            dirty_rect(s, x, y, end - x, 1);
        } else {
            unsigned first = end, last = x;
            for (unsigned i = 0; i < end - x; ++i) {
                unsigned color = bytes[i] & mask;
                if (color == s->key) continue;
                dst[i] = color;
                if (first == end) first = x + i;
                last = x + i + 1;
            }
            if (last > first) dirty_rect(s, first, y, last - first, 1);
        }
    }
    s->pos += n;
    s->remaining -= n;
    return n;
}
static void draw(struct surface *s, unsigned code, const uint8_t *p,
                 const struct q9a_console_devices *devices)
{
    unsigned x = 256 * p[0] + p[1], y = p[2], u = 256 * p[3] + p[4], v = p[5];
    unsigned c = index_color(s, p[gfx_length(code) - 1]);
    switch (code) {
    case 0x72:
        if (p[0] != index_color(s, p[0]))
            break;
        s->colors[p[0]] = (p[1] << 16) | (p[2] << 8) | p[3];
        dirty_all(s);
        break;
    case 0x73:
        fill_view(s, c);
        break;
    case 0x74:
        plot(s, x, y, c);
        break;
    case 0x75:
    case 0x76:
    case 0x77:
        if (x >= surface_width(s) || u >= surface_width(s) || y >= surface_height(s) || v >= surface_height(s))
            break;
        if (code == 0x75)
            segment(s, x, y, u, v, c);
        else if (code == 0x76) {
            segment(s, x, y, u, y, c);
            segment(s, u, y, u, v, c);
            segment(s, u, v, x, v, c);
            segment(s, x, v, x, y, c);
        } else {
            unsigned left = x < u ? x : u, right = x < u ? u : x;
            for (unsigned j = y < v ? y : v; j <= (y < v ? v : y); ++j)
                for (unsigned i = left; i <= right; ++i)
                    plot(s, i, j, c);
        }
        break;
    case 0x78:
        circle(s, x, y, p[3], c);
        break;
    case 0x7d:
        copy_rect(s, x, y, u, v, 256 * p[6] + p[7], p[8]);
        break;
    case 0x79:
    case 0x7e:
        if (u && u <= surface_width(s) && v && v <= surface_height(s)) {
            s->key = code == 0x7e ? c : 256;
            s->start = x;
            s->stride = u;
            s->pos = y * u;
            s->remaining = u * v;
        }
        break;
    case 0x7b:
        if (p[3] < 128)
            for (unsigned j = 0; j < 8; j++)
                for (unsigned i = 0; i < 8; i++)
                    if (wm_font[p[3]][j] & (1 << i))
                        plot(s, x + i, y + j, c);
        break;
    case 0x7c:
        flood(s, x, y, c, devices);
        break;
    }
}
