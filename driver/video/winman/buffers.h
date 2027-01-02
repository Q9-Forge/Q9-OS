#include "unicode.h"
/* One arena allocation per GP buffer, including the descriptor. The index
 * has one head per protocol group, with buffers ordered by number. */
static uint64_t gp_used;
static unsigned revision;
struct buffer {
    struct buffer *next;
    unsigned key, capacity, version, width, height;
    uint16_t format, glyphs;
    uint8_t bytes[];
};
static struct buffer *groups[256];
static unsigned temporary[WM_COUNT];
static unsigned saved_fg[WM_COUNT];
struct transfer {
    unsigned remaining, used;
    struct buffer *pending;
};
static struct transfer transfers[WM_COUNT];

static int list_buffers(struct q9a_gp_list *out, size_t size)
{
    if (!out || size != sizeof(*out) || out->cursor > 0x1ffff) return -225;
    /* Cursor is an inclusive key plus a staging bit, never a kernel address.
     * A published image precedes its in-progress replacement. */
    unsigned start = out->cursor;
    out->used = gp_used;
    out->count = out->cursor = 0;
    for (unsigned g = start >> 9; g < 256; ++g) {
        for (struct buffer *b = groups[g]; b; b = b->next) {
            unsigned position = 2*b->key + !b->version;
            if (position < start) continue;
            if (out->count == Q9A_GP_PAGE) {
                out->cursor = position;
                return 0;
            }
            out->slots[out->count++] = (struct q9a_gp_info){
                b->key, b->width, b->height, b->format, !b->version, b->capacity};
        }
    }
    return 0;
}

static unsigned word(const uint8_t *p) { return p[0] * 256u + p[1]; }
static unsigned length_field(const uint8_t *p, int extended)
{
    return extended ? (word(p) << 16) | word(p + 2) : word(p);
}
static struct buffer *lookup(unsigned key)
{
    for (struct buffer *b = groups[(key >> 8) & 255]; b && b->key <= key; b = b->next)
        if (b->key == key && b->version) return b;
    return 0;
}
static void release(struct buffer *b)
{
    struct buffer **link = &groups[b->key >> 8];
    while (*link != b) link = &(*link)->next;
    *link = b->next;
    gp_used -= b->capacity;
    devices.release(b, sizeof(*b) + b->capacity);
}
static struct buffer *reserve(unsigned key, unsigned size)
{
    if (!devices.allocate || !devices.release || key > 65535 || !(key >> 8) ||
        !(key & 255) || !size || size > UINT32_MAX - sizeof(struct buffer))
        return 0;
    struct buffer **link = &groups[key >> 8];
    while (*link && (*link)->key <= key) {
        if ((*link)->key == key && !(*link)->version) return 0;
        link = &(*link)->next;
    }
    struct buffer *b = devices.allocate(sizeof(*b) + size);
    if (b) {
        b->key = key;
        b->capacity = size;
        b->next = *link;
        *link = b;
        gp_used += size;
    }
    return b;
}
static unsigned generation(void)
{
    if (!++revision)
        ++revision;
    return revision;
}
static void define_buffer(const uint8_t *a, int extended)
{
    if (a[0] != 255 && !lookup(word(a))) {
        struct buffer *b = reserve(word(a), length_field(a + 2, extended));
        if (b)
            b->version = generation();
    }
}
static void kill_buffer(unsigned key)
{
    struct buffer *b = groups[key >> 8];
    while (b) {
        struct buffer *next = b->next;
        if (!(key & 255) || key == b->key) {
            for (unsigned j = 0; j < WM_COUNT; ++j)
                if (transfers[j].pending == b)
                    transfers[j].pending = 0; /* Drain remaining payload literally. */
            release(b);
        }
        b = next;
    }
}
/* Optional scratch groups belong to the foreground session. Ordinary
 * shared GP buffers retain the Level 2 lifetime until explicit KilBuf. */
static int claim_group(unsigned id)
{
    if (temporary[id]) return temporary[id];
    for (unsigned g = 199; g; --g) {
        if (groups[g]) continue;
        unsigned j = 0;
        while (j < WM_COUNT && temporary[j] != g) ++j;
        if (j == WM_COUNT) {
            saved_fg[id] = windows[id].fg;
            temporary[id] = g;
            return (int)g;
        }
    }
    return -207;
}
static void end_group(unsigned id)
{
    if (!temporary[id]) return;
    if (transfers[id].pending && (transfers[id].pending->key >> 8) == temporary[id])
        transfers[id] = (struct transfer){0};
    kill_buffer(temporary[id] << 8);
    windows[id].fg = saved_fg[id];
    temporary[id] = 0;
}
static void begin_load(unsigned id, const uint8_t *a, int extended)
{
    unsigned key = word(a), w = word(a + 3), h = word(a + 5), n = length_field(a + 7, extended);
    struct transfer *t = &transfers[id];
    *t = (struct transfer){n, 0, 0};
    struct buffer *old = lookup(key);
    int rgb = a[2] == 0x89;
    if (a[0] == 255 || !n || (old && n > old->capacity && !(rgb && old->format == 0x89)))
        return;
    if (rgb) {
        if (!extended || !w || !h || w > 2048 || h > 2048 || w * h > 1920u * 1080u || n != 3 * w * h)
            return;
    } else if (a[2] == 8 || a[2] == 0x88) {
        /* Type 8 pads odd-width rows to a byte. Native indices take one byte. */
        unsigned stride = a[2] == 8 ? (w+1)/2 : w;
        if (!w || !h || n != stride*h) return;
    } else if (a[2] == 0x86) {
        /* Two bits per pixel, four pixels per byte. */
        if (!w || w > 32 || (w & 3) || !h || h > 32 || n != w * h / 4)
            return;
    } else if (a[2] == 5) {
        if ((w != 6 && w != 8) || h != 8 || (n != 1024 && n != 2048))
            return;
    } else if (a[2] == 0x85) {
        unsigned size = h * ((w + 3) / 4);
        if (!((w == 8 && h == 16) || ((w == 12 || w == 24) && h == 32) ||
              (w == 15 && h == 22) || ((w == 24 || w == 30) && h == 45)) ||
            (n != 95 * size && n != WM_SLOTS * size && n != WM_GLYPHS * size))
            return;
    } else {
        return;
    }
    /* Reuse a reserved but empty buffer. Stage replacements separately. */
    struct buffer *b = old && !old->format ? old : reserve(key, old && old->capacity > n ? old->capacity : n);
    if (b) {
        b->version = 0;
        b->width = w;
        b->height = h;
        b->format = a[2];
        b->glyphs = a[2] == 5 ? n/8 : a[2] == 0x85 ? n/(h*((w+3)/4)) : 0;
        t->pending = b;
    }
}
static unsigned load_bytes(unsigned id, const uint8_t *src, unsigned count)
{
    struct transfer *t = &transfers[id];
    unsigned n = count < t->remaining ? count : t->remaining;
    struct buffer *b = t->pending;
    if (b)
        for (unsigned i = 0; i < n; ++i)
            b->bytes[t->used + i] = src[i];
    t->used += n;
    t->remaining -= n;
    if (!t->remaining && b) {
        struct buffer *old = lookup(b->key);
        if (old)
            release(old);
        b->version = generation();
        t->pending = 0;
        if (b->format != 8 && b->format != 0x88) redraw();
    }
    return n;
}
static struct wm_font_view font_view(unsigned key)
{
    /* Slot zero follows the grid within the selected family. */
    if (!(key & 255)) {
        unsigned group = key ? key : 0xc800;
        unsigned hd = cw == 15 && ch == 22 ? 4 :
                      (cw == 24 || cw == 30 || cw == 48) && ch == 45 ? 5 : 0;
        struct buffer *uhd = cw == 30 && ch == 45 ? lookup(group + 6) : 0;
        if (uhd && uhd->format == 0x85) hd = 6;
        struct buffer *wide = hd ? lookup(group + hd) : 0;
        key = group + (wide && wide->format == 0x85 ? hd : rows != 24 ? 1 : cols == 40 ? 3 : 2);
    }
    struct buffer *b = lookup(key);
    if (!b || (b->format != 5 && b->format != 0x85))
        return (struct wm_font_view){0};
    return (struct wm_font_view){b->bytes, b->width, b->height, b->format, b->version, b->glyphs};
}
