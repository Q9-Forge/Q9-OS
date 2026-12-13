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

static inline void wm_grid_fallback(struct q9a_window_defaults *d, unsigned id)
{
    /* Leave an unspecified primary window at the manager's startup settings. */
    if (d->type || !id) return;
    if (id < WM_BASE) {
        unsigned x = id % WM_ACROSS, y = id / WM_ACROSS;
        unsigned left = x * WM_COLS / WM_ACROSS, height = WM_ROWS / WM_DOWN_COUNT;
        *d = wm_text_window(left, y * height, (x + 1) * WM_COLS / WM_ACROSS - left, height, 0);
    } else {
        unsigned offset = (id - WM_BASE + 1) * 3;
        *d = wm_text_window(offset, offset, 64, 24, 0);
    }
}
#endif
