/* WINMAN indexed drawing. Keep the last presented frame stable during redraws. */
#define font8x8_basic wm_font
#include "../pi400/font8x8_basic.h"
#undef font8x8_basic
struct surface {
    unsigned mode, x0, y0, x1, y1;
    unsigned remaining, pos, stride;
    uint16_t start, key; /* 256 selects an opaque upload. */
    uint32_t colors[256], palette[256];
    uint8_t back[WM_HEIGHT * WM_WIDTH], front[WM_HEIGHT * WM_WIDTH];
};
static struct surface surfaces[WM_COUNT];

static void dirty_all(struct surface *s)
{
    s->x0 = s->y0 = 0;
    s->x1 = WM_WIDTH;
    s->y1 = WM_HEIGHT;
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
    if (!w || !h || w > WM_WIDTH || h > WM_HEIGHT || x >= WM_WIDTH || dx >= WM_WIDTH ||
        y >= WM_HEIGHT || dy >= WM_HEIGHT || (x == dx && y == dy))
        return;
    unsigned maxw = WM_WIDTH - (x > dx ? x : dx);
    unsigned maxh = WM_HEIGHT - (y > dy ? y : dy);
    if (w > maxw) w = maxw;
    if (h > maxh) h = maxh;
    for (unsigned i = 0; i < h; ++i) {
        unsigned row = dy > y ? h - 1 - i : i;
        const uint8_t *src = s->back + (y + row) * WM_WIDTH + x;
        uint8_t *dst = s->back + (dy + row) * WM_WIDTH + dx;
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
    if (x >= WM_WIDTH || y >= WM_HEIGHT)
        return;
    s->back[y * WM_WIDTH + x] = color;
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
static void flood(struct surface *s, unsigned x, unsigned y, unsigned color)
{
    static uint16_t queue[WM_WIDTH * WM_HEIGHT];
    if (x >= WM_WIDTH || y >= WM_HEIGHT)
        return;
    unsigned first = 0, last = 0, seed = y * WM_WIDTH + x, old = s->back[seed];
    if (color == old)
        return;
    queue[last++] = seed;
    s->back[seed] = color;
    while (first < last) {
        unsigned n = queue[first++], col = n % WM_WIDTH;
        unsigned next[] = {col ? n - 1 : n, col + 1 < WM_WIDTH ? n + 1 : n, n - WM_WIDTH, n + WM_WIDTH};
        for (unsigned i = 0; i < 4; ++i) {
            unsigned k = next[i];
            if (k < WM_WIDTH * WM_HEIGHT && s->back[k] == old) {
                s->back[k] = color;
                queue[last++] = k;
            }
        }
    }
    dirty_all(s);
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
    if (y < WM_HEIGHT && x < WM_WIDTH) {
        unsigned end = x + n < WM_WIDTH ? x + n : WM_WIDTH;
        uint8_t *dst = s->back + y * WM_WIDTH + x;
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
static void draw(struct surface *s, unsigned code, const uint8_t *p)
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
        for (unsigned i = 0; i < sizeof(s->back); i++)
            s->back[i] = c;
        dirty_all(s);
        break;
    case 0x74:
        plot(s, x, y, c);
        break;
    case 0x75:
    case 0x76:
    case 0x77:
        if (x >= WM_WIDTH || u >= WM_WIDTH || y >= WM_HEIGHT || v >= WM_HEIGHT)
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
        if (u && u <= WM_WIDTH && v && v <= WM_HEIGHT) {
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
        flood(s, x, y, c);
        break;
    }
}
