/* Software overlay in scanout order. No pointer into WINMAN survives a call. */
static struct {
    unsigned x, y, width, height;
    uint8_t image[256];
    uint32_t under[1024];
} overlay;
static unsigned ink_at(const uint8_t *image, unsigned i)
{
    return (image[i / 4] >> (2 * (i % 4))) & 3;
}
static uint32_t pointer_color(unsigned ink, uint32_t under)
{
    return ink == 1 ? 0 : ink == 2 ? 0xffffff : under ^ 0xffffff;
}
static void pointer_pixels(int show)
{
    if (show)
        framebuffer_read_barrier();
    for (unsigned y = 0; y < overlay.height && overlay.y + y < screen.height; y++) {
        volatile uint32_t *dst = screen.pixels + (overlay.y + y) * screen.pitch + overlay.x;
        for (unsigned x = 0; x < overlay.width && overlay.x + x < screen.width; x++) {
            unsigned i = y * overlay.width + x;
            unsigned ink = ink_at(overlay.image, i);
            if (!ink)
                continue;
            if (show) {
                overlay.under[i] = dst[x];
                dst[x] = pointer_color(ink, overlay.under[i]);
            } else
                dst[x] = overlay.under[i];
        }
    }
}
static void erase_pointer(void)
{
    if (overlay.width)
        pointer_pixels(0);
    overlay.width = 0;
}
static int set_pointer(const struct wm_pointer *p)
{
    if (!p || (p->image && (!p->width || p->width > 32 || (p->width & 3) ||
        !p->height || p->height > 32 || p->x >= grid_cols * cell_width ||
        p->y >= grid_rows * cell_height)))
        return -1;
    if (!p->image) {
        erase_pointer();
        return 0;
    }

    /* Keep the old cursor visible while capturing newly covered pixels.
     * Reuse saved background at overlaps, including for inverted pixels. */
    static uint32_t next_under[1024];
    unsigned left = offset_x + p->x, top = offset_y + p->y;
    framebuffer_read_barrier();
    for (unsigned y = top; y < top + p->height && y < screen.height; ++y) {
        volatile uint32_t *row = screen.pixels + y * screen.pitch;
        for (unsigned x = left; x < left + p->width && x < screen.width; ++x) {
            unsigned i = (y - top) * p->width + x - left;
            unsigned ink = ink_at(p->image, i);
            if (!ink)
                continue;
            unsigned old = (y - overlay.y) * overlay.width + x - overlay.x;
            unsigned prior = x - overlay.x < overlay.width && y - overlay.y < overlay.height ?
                             ink_at(overlay.image, old) : 0;
            next_under[i] = prior ? overlay.under[old] : row[x];
            if (ink != prior)
                row[x] = pointer_color(ink, next_under[i]);
        }
    }
    /* Restore only the uncovered trailing edge. */
    for (unsigned y = overlay.y; y < overlay.y + overlay.height && y < screen.height; ++y) {
        for (unsigned x = overlay.x; x < overlay.x + overlay.width && x < screen.width; ++x) {
            unsigned i = (y - overlay.y) * overlay.width + x - overlay.x;
            if (ink_at(overlay.image, i) && !(x - left < p->width && y - top < p->height &&
                ink_at(p->image, (y - top) * p->width + x - left)))
                screen.pixels[y * screen.pitch + x] = overlay.under[i];
        }
    }
    overlay.x = left;
    overlay.y = top;
    overlay.width = p->width;
    overlay.height = p->height;
    for (unsigned i = 0; i < p->width * p->height; ++i)
        overlay.under[i] = next_under[i];
    for (unsigned i = 0; i < p->width * p->height / 4; ++i)
        overlay.image[i] = p->image[i];
    return 0;
}
static int intersects_pointer(unsigned x, unsigned y, unsigned width, unsigned height)
{
    if (!overlay.width)
        return 0;
    unsigned left = offset_x + x, top = offset_y + y;
    return left < overlay.x + overlay.width && left + width > overlay.x &&
           top < overlay.y + overlay.height && top + height > overlay.y;
}
