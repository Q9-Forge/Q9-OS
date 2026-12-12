/* Shared Level 2 group/buffer namespace. Only complete uploads are visible.
 * WINMAN serializes display writes. Offsets survive compaction between spans. */
enum { GP_SLOTS = Q9A_GP_SLOTS, GP_BYTES = 144 * 1024 };
static uint8_t pool[GP_BYTES];
static unsigned pool_end, revision;
struct buffer {
    unsigned key, offset, capacity, version, width, height, format;
};
static struct buffer buffers[GP_SLOTS];
struct transfer {
    unsigned remaining, used;
    struct buffer *pending;
};
static struct transfer transfers[WM_COUNT];

static int list_buffers(struct q9a_gp_list *out, size_t size)
{
    if (!out || size != sizeof(*out))
        return -225;
    out->used = pool_end;
    out->total = GP_BYTES;
    for (unsigned i = 0; i < GP_SLOTS; ++i) {
        const struct buffer *b = &buffers[i];
        out->slots[i] = (struct q9a_gp_info){b->key, b->width, b->height, b->format,
                                             b->capacity && !b->version, b->capacity};
    }
    return 0;
}

static unsigned word(const uint8_t *p) { return p[0] * 256u + p[1]; }

static struct buffer *lookup(unsigned key)
{
    for (unsigned i = 0; i < GP_SLOTS; i++)
        if (buffers[i].key == key && buffers[i].capacity && buffers[i].version)
            return &buffers[i];
    return 0;
}
static void release(struct buffer *b)
{
    unsigned end = b->offset + b->capacity;
    for (unsigned i = end; i < pool_end; ++i)
        pool[i - b->capacity] = pool[i];
    pool_end -= b->capacity;
    for (unsigned i = 0; i < GP_SLOTS; ++i)
        if (buffers[i].offset >= end)
            buffers[i].offset -= b->capacity;
    *b = (struct buffer){0};
}
static struct buffer *reserve(unsigned key, unsigned size)
{
    if (!(key >> 8) || !(key & 255) || !size || size > GP_BYTES - pool_end)
        return 0;
    struct buffer *slot = 0;
    for (unsigned i = 0; i < GP_SLOTS; i++) {
        if (!buffers[i].capacity)
            slot = &buffers[i];
        else if (buffers[i].key == key && !buffers[i].version)
            return 0; /* Another window is uploading this key. */
    }
    if (slot) {
        *slot = (struct buffer){key, pool_end, size, 0, 0, 0, 0};
        pool_end += size;
    }
    return slot;
}
static unsigned generation(void)
{
    if (!++revision)
        ++revision;
    return revision;
}
static void define_buffer(const uint8_t *a)
{
    if (a[0] != 255 && !lookup(word(a))) {
        struct buffer *b = reserve(word(a), word(a + 2));
        if (b)
            b->version = generation();
    }
}
static void kill_buffer(unsigned key)
{
    for (unsigned i = 0; i < GP_SLOTS; ++i) {
        struct buffer *b = &buffers[i];
        if (!b->capacity || (key & 255 ? key != b->key : (key >> 8) != (b->key >> 8)))
            continue;
        for (unsigned j = 0; j < WM_COUNT; ++j)
            if (transfers[j].pending == b)
                transfers[j].pending = 0; /* Drain its remaining bytes literally. */
        release(b);
    }
}
static void begin_load(unsigned id, const uint8_t *a)
{
    unsigned key = word(a), w = word(a + 3), h = word(a + 5), n = word(a + 7);
    struct transfer *t = &transfers[id];
    *t = (struct transfer){n, 0, 0};
    struct buffer *old = lookup(key);
    if (a[0] == 255 || !n || (old && n > old->capacity))
        return;
    if (a[2] == 0x86) {
        /* Two bits per pixel, four pixels per byte. */
        if (!w || w > 32 || (w & 3) || !h || h > 32 || n != w * h / 4)
            return;
    } else if (a[2] == 5) {
        if ((w != 6 && w != 8) || h != 8 || (n != 1024 && n != 2048))
            return;
    } else if (a[2] != 0x85 || !((w == 8 && h == 16) || ((w == 12 || w == 24) && h == 32)) ||
               n != 95 * h * (w / 4))
        return;
    /* Reuse a reserved but empty buffer. Stage replacements separately. */
    struct buffer *b = old && !old->format ? old : reserve(key, old ? old->capacity : n);
    if (b) {
        b->version = 0;
        b->width = w;
        b->height = h;
        b->format = a[2];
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
            pool[b->offset + t->used + i] = src[i];
    t->used += n;
    t->remaining -= n;
    if (!t->remaining && b) {
        struct buffer *old = lookup(b->key);
        if (old)
            release(old);
        b->version = generation();
        t->pending = 0;
        redraw();
    }
    return n;
}
static struct wm_font_view font_view(unsigned key)
{
    /* Slot zero follows the grid within the selected family. */
    if (!(key & 255))
        key = (key ? key : 0xc800) + (rows != 24 ? 1 : cols == 40 ? 3 : 2);
    struct buffer *b = lookup(key);
    if (!b || (b->format != 5 && b->format != 0x85))
        return (struct wm_font_view){0};
    return (struct wm_font_view){pool + b->offset, b->width, b->height, b->format, b->version};
}
