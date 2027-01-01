#ifndef Q9_WINDOW_H
#define Q9_WINDOW_H
#include <stdint.h>
#include "limits.inc"

/* Character spans are consumed synchronously. No pointers survive a blit. */
enum { WM_COLS = 128, WM_ROWS = 48, WM_BASE = 20, WM_COUNT = Q9_WINDOW_COUNT, WM_ACROSS = 5, WM_DOWN_COUNT = 4 };
enum { WM_WIDTH = 320, WM_HEIGHT = 200, WM_WIDE_WIDTH = 640, WM_WIDE_HEIGHT = 240 };
enum { WM_LABEL_WIDTH = 8, WM_LABEL_HEIGHT = 12, WM_LABEL_CAPACITY = 512 };
/* Share the exact integer letterboxing rules between input and rendering. */
static inline void wm_fit_canvas(unsigned width, unsigned height, unsigned *vw, unsigned *vh)
{
    *vw = width * 3 > height * 4 ? height * 4 / 3 : width;
    *vh = height * 4 > width * 3 ? width * 3 / 4 : height;
}
/* An optional pixel clip in grid-relative coordinates. dx/dy shift the
 * destination without changing its character grid. Width zero uses cell mode. */
struct wm_clip { unsigned x, y, w, h, dx, dy; };
struct wm_font_view {
    const uint8_t *bytes;
    unsigned width, height, format, version, glyphs;
};
struct wm_label {
    uint16_t x;
    uint8_t y, glyph, color;
};
/* Destination in grid cells. Dirty source bounds are half-open. */
struct wm_raster {
    unsigned x, y, w, h;
    unsigned left, row, count;
    const uint8_t *pixels;
    const uint32_t *palette;
    unsigned x0, y0, x1, y1;
    struct wm_clip clip;
    unsigned trim_right, trim_bottom; /* unused pixels of the last cell in each direction */
    const struct wm_label *labels;
    unsigned label_count;
    struct wm_font_view label_font;
    unsigned source_width, source_height;
};
struct wm_cell {
    uint16_t glyph; /* font slot or strokes, see unicode.h above 255 */
    uint8_t attr, style;
};
/* The cursor image is borrowed for a synchronous call. Coordinates are
 * pixels relative to the grid. A null image hides the pointer. */
struct wm_pointer {
    unsigned x, y, width, height;
    const uint8_t *image;
};
struct wm_span {
    unsigned x, y, count;
    const struct wm_cell *cells;
    const uint32_t *palette;
    struct wm_font_view font;
    const uint32_t *background;
    unsigned cursor; /* zero for underline, otherwise 1 + font character */
    struct wm_clip clip;
};
/* A desktop image is borrowed synchronously and clipped to exposed pixels. */
struct wm_image_span {
    struct wm_span text;
    const uint8_t *rgb;
    unsigned width, height;
    struct wm_clip pane;
};
struct wm_backdrop {
    const uint8_t *rgb;
    unsigned width, height;
    struct wm_clip clip;
};
enum { WM_UNDERLINE = 1, WM_CURSOR = 2, WM_BLINK = 4, WM_BOLD = 128 };
/* The compositor resolves text blink before sending cells to the renderer.
 * On a rendered span, that bit identifies shaded frame cells. */
enum { WM_FRAME_CHROME = WM_BLINK };
/* Frame cells use 8×16 pixel art independent of the terminal font. */
enum { WM_FRAME_ICON = 8, WM_FRAME_BOTTOM = 16, WM_FRAME_LEFT = 32, WM_FRAME_RIGHT = 64 };
#define WM_FRAME (WM_FRAME_ICON | WM_FRAME_BOTTOM | WM_FRAME_LEFT | WM_FRAME_RIGHT)
enum { WM_ICON_ACTIVE, WM_ICON_CLOSE, WM_ICON_PENDING, WM_ICON_MINIMIZE };
/* Q9D_STATUS reports the zero-based keyboard destination and its working area. */
struct wm_status { unsigned focus, columns, rows, graphics; };

/* Keyboard events above the byte range cannot collide with SCF input. */
enum {
    WM_FIRST = 256,
    WM_NEXT = WM_FIRST + 4,
    WM_PREVIOUS,
    WM_MAX,
    WM_GRID,
    WM_HORIZONTAL,
    WM_VERTICAL,
    WM_LEFT,
    WM_RIGHT,
    WM_UP,
    WM_DOWN,
    WM_DEV,
    WM_40,
    WM_80,
    WM_NATIVE,
    WM_TEXT,
    WM_MOSAIC,
    WM_CASCADE,
    WM_SWITCH, WM_BACK,
    WM_F1
};
#endif
