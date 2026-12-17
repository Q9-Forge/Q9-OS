//-------------------------------------------------------------------------------------------------
// File:         test_q9wdrv.c
//
// Description:  Host unit tests for the portable C Q9 window/framebuffer graphics driver (q9wdrv.c):
//               verifies all 7 video modes, clipping, logic ops, Line, Line_OE, Rect, Fill,
//               Circle, and out-of-bounds parameter handling.
// Owner:        afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//-------------------------------------------------------------------------------------------------

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "q9wdrv.h"

static int failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", (msg), __LINE__); \
        failures++; \
    } \
} while (0)

static void test_all_modes(void)
{
    uint8_t vram[64 * 192];
    struct q9wdrv_fb fb;
    struct q9wdrv_plotter st;
    uint32_t out = 0;
    const uint32_t modes[7] = {
        Q9WDRV_MODE_INDEXED1, Q9WDRV_MODE_INDEXED2, Q9WDRV_MODE_INDEXED4,
        Q9WDRV_MODE_INDEXED8, Q9WDRV_MODE_RGB565, Q9WDRV_MODE_RGB555I, Q9WDRV_MODE_RGB888
    };
    const uint32_t colors[7] = { 1U, 3U, 0x0AU, 0xA5U, 0xF81FU, 0x7C1FU, 0x123456U };
    int i;

    memset(&st, 0, sizeof(st));
    for (i = 0; i < 7; i++) {
        memset(vram, 0, sizeof(vram));
        fb.vram = vram;
        fb.stride = 48U;
        fb.height = 32U;
        fb.mode = modes[i];

        q9wdrv_plot_pixel(&fb, &st, 5, 7, colors[i]);
        CHECK(q9wdrv_get_pixel(&fb, 5, 7, &out) == 0, "get_pixel valid");
        CHECK(out == colors[i], "pixel value round-trip");
        CHECK(q9wdrv_get_pixel(&fb, 4, 7, &out) == 0 && out == 0U, "neighbor untouched");
        CHECK(q9wdrv_get_pixel(&fb, -1, 0, &out) == -(int32_t)Q9WDRV_ERR_PARAM, "oob x<0");
        CHECK(q9wdrv_get_pixel(&fb, 0, 32, &out) == -(int32_t)Q9WDRV_ERR_PARAM, "oob y>=h");
    }
}

static void test_primitives(void)
{
    uint8_t vram[64 * 64];
    struct q9wdrv_fb fb;
    struct q9wdrv_plotter st;
    uint32_t out = 0;
    int x;
    int y;

    memset(vram, 0, sizeof(vram));
    memset(&st, 0, sizeof(st));
    fb.vram = vram;
    fb.stride = 64U;
    fb.height = 64U;
    fb.mode = Q9WDRV_MODE_INDEXED8;

    // Diagonal line (10,10) -> (15,15)
    st.draw_x = 10;
    st.draw_y = 10;
    st.fg_col = 7U;
    q9wdrv_do_line(&fb, &st, 5, 5, 0);
    CHECK(st.draw_x == 15 && st.draw_y == 15, "line updates draw position");
    for (x = 10; x <= 15; x++) {
        CHECK(q9wdrv_get_pixel(&fb, x, x, &out) == 0 && out == 7U, "diagonal line pixel");
    }

    // Line_OE omits final endpoint
    memset(vram, 0, sizeof(vram));
    st.draw_x = 2;
    st.draw_y = 2;
    q9wdrv_do_line(&fb, &st, 4, 0, 1);
    CHECK(st.draw_x == 6 && st.draw_y == 2, "line_oe updates draw position");
    CHECK(q9wdrv_get_pixel(&fb, 5, 2, &out) == 0 && out == 7U, "line_oe penultimate set");
    CHECK(q9wdrv_get_pixel(&fb, 6, 2, &out) == 0 && out == 0U, "line_oe endpoint omitted");

    // Rect outline & Fill
    memset(vram, 0, sizeof(vram));
    st.draw_x = 4;
    st.draw_y = 4;
    st.fg_col = 9U;
    q9wdrv_do_rect(&fb, &st, 4, 4, 0);
    CHECK(q9wdrv_get_pixel(&fb, 4, 4, &out) == 0 && out == 9U, "rect corner");
    CHECK(q9wdrv_get_pixel(&fb, 6, 6, &out) == 0 && out == 0U, "rect interior empty");

    st.draw_x = 20;
    st.draw_y = 20;
    st.fg_col = 11U;
    q9wdrv_do_rect(&fb, &st, 3, 3, 1);
    for (y = 20; y <= 23; y++) {
        for (x = 20; x <= 23; x++) {
            CHECK(q9wdrv_get_pixel(&fb, x, y, &out) == 0 && out == 11U, "fill pixel");
        }
    }

    // Circle does not move draw_x/draw_y
    memset(vram, 0, sizeof(vram));
    st.draw_x = 30;
    st.draw_y = 30;
    st.fg_col = 5U;
    q9wdrv_do_circle(&fb, &st, 6);
    CHECK(st.draw_x == 30 && st.draw_y == 30, "circle preserves position");
    CHECK(q9wdrv_get_pixel(&fb, 36, 30, &out) == 0 && out == 5U, "circle east");
    CHECK(q9wdrv_get_pixel(&fb, 24, 30, &out) == 0 && out == 5U, "circle west");
    CHECK(q9wdrv_get_pixel(&fb, 30, 36, &out) == 0 && out == 5U, "circle south");
    CHECK(q9wdrv_get_pixel(&fb, 30, 24, &out) == 0 && out == 5U, "circle north");

    // Clipping & XOR logic op
    st.clip_on = 1U;
    st.clip_x0 = 10;
    st.clip_y0 = 10;
    st.clip_x1 = 12;
    st.clip_y1 = 12;
    q9wdrv_plot_pixel(&fb, &st, 9, 10, 15U);
    CHECK(q9wdrv_get_pixel(&fb, 9, 10, &out) == 0 && out == 0U, "clipped outside");
    q9wdrv_plot_pixel(&fb, &st, 11, 11, 0x0FU);
    st.lop = Q9WDRV_LOP_XOR;
    q9wdrv_plot_pixel(&fb, &st, 11, 11, 0x03U);
    CHECK(q9wdrv_get_pixel(&fb, 11, 11, &out) == 0 && out == 0x0CU, "XOR logic op");
}

int main(void)
{
    test_all_modes();
    test_primitives();
    if (failures == 0) {
        printf("q9wdrv host tests: OK (all 7 modes + primitives + clip + lop)\n");
        return 0;
    }
    fprintf(stderr, "q9wdrv host tests: %d failures\n", failures);
    return 1;
}
