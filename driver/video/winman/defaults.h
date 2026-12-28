#ifndef Q9_WM_DEFAULTS_H
#define Q9_WM_DEFAULTS_H
#include "window.h"
#include "../../../include/q9driver.h"

/* All IDs here are zero-based. Explicit descriptor options take precedence. */
static inline struct q9a_window_defaults wm_text_window(unsigned x, unsigned y,
        unsigned width, unsigned height, unsigned background)
{
    return (struct q9a_window_defaults){255, x, y, width, height, 15, background, 11, 0, 0xcc01};
}

static inline struct q9a_window_defaults wm_primary(void)
{
    struct q9a_window_defaults d = wm_text_window(0, 0, 80, 24, 0);
    d.type = 2;
    return d;
}

static inline struct q9a_window_defaults wm_overlapping(unsigned id)
{
    if (!id) return wm_primary();
    if (id < 4) {
        static const uint8_t backgrounds[] = {0, 1, 5, 3};
        return wm_text_window(16 * id, 5 * id, 76, 28, backgrounds[id]);
    }
    return wm_text_window(id % WM_ACROSS * 16, id / WM_ACROSS * 4, 60, 26, id % 7 + 1);
}

/* Only WinMan knows the native grid, which can differ from the active mode. */
static inline struct q9a_window_defaults wm_grid_defaults(unsigned id, unsigned cols, unsigned rows)
{
    if (id < WM_BASE && cols >= 4 * WM_ACROSS && rows >= 3 * WM_DOWN_COUNT) {
        unsigned x = id % WM_ACROSS, y = id / WM_ACROSS;
        unsigned left = x * cols / WM_ACROSS, top = y * rows / WM_DOWN_COUNT;
        return wm_text_window(left, top, (x + 1) * cols / WM_ACROSS - left,
                              (y + 1) * rows / WM_DOWN_COUNT - top, 0);
    }
    unsigned offset = (id < WM_BASE ? id : id - WM_BASE + 1) * 3;
    unsigned width = cols < 64 ? cols : 64, height = rows < 24 ? rows : 24;
    return wm_text_window(offset % (cols - width + 1), offset % (rows - height + 1),
                          width, height, 0);
}
#endif
