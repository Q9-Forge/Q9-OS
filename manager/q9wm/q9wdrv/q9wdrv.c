//-------------------------------------------------------------------------------------------------
// File:         q9wdrv.c
//
// Description:  Portable C implementation of the Q9 window/framebuffer graphics driver (q9wdrv).
//               Clean, target-agnostic C supporting all 7 video modes (INDEXED1/2/4/8, RGB565, RGB555I, RGB888) and
//               Q9 graphics plotter primitives (Move, MvRel, Point, Line, Line_OE, Rect, Fill, Circle,
//               Color, Log_Op, Clip, FBGetPx).
// Owner:        afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//-------------------------------------------------------------------------------------------------

#include "q9wdrv.h"

#ifndef Q9WDRV_HOST_TEST
#define B(a) *(uint8_t *)(a)
#define W(a) *(uint16_t *)(a)
#define L(a) *(uint32_t *)(a)
#endif

// Caller register frame offsets (OS-9 / Q9 68k)
#define R_D1    4U
#define R_D2    8U
#define R_D3    12U
#define R_D4    16U

static uint32_t mul_u32(uint32_t a, uint32_t b)
{
    uint32_t res = 0U;

    while (b != 0U) {
        if ((b & 1U) != 0U) res = res + a;
        a = a << 1;
        b = b >> 1;
    }
    return res;
}

static uint32_t div3_u32(uint32_t n)
{
    uint32_t q = 0U;

    while (n >= 3U) {
        n = n - 3U;
        q = q + 1U;
    }
    return q;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9wdrv_mode_width
// Description:  Return display width in pixels derived from scanline stride and video mode.
//-------------------------------------------------------------------------------------------------
uint32_t q9wdrv_mode_width(uint32_t stride, uint32_t mode)
{
    if (mode == Q9WDRV_MODE_INDEXED1) return stride << 3;
    if (mode == Q9WDRV_MODE_INDEXED2) return stride << 2;
    if (mode == Q9WDRV_MODE_INDEXED4) return stride << 1;
    if (mode == Q9WDRV_MODE_INDEXED8) return stride;
    if (mode == Q9WDRV_MODE_RGB565 || mode == Q9WDRV_MODE_RGB555I) return stride >> 1;
    if (mode == Q9WDRV_MODE_RGB888) return div3_u32(stride);
    return 0U;
}

static uint32_t apply_lop(uint32_t dst, uint32_t src, uint32_t bmsk, uint16_t lop)
{
    uint32_t res;

    if (lop == Q9WDRV_LOP_AND) {
        res = dst & src;
    } else if (lop == Q9WDRV_LOP_XOR) {
        res = dst ^ src;
    } else if (lop == Q9WDRV_LOP_OR) {
        res = dst | src;
    } else {
        res = src;
    }
    if (bmsk != 0U) {
        res = (dst & ~bmsk) | (res & bmsk);
    }
    return res;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9wdrv_get_pixel
// Description:  Read a single pixel at absolute coordinates (x, y). Returns 0 on success or
//               -Q9WDRV_ERR_PARAM if (x, y) is outside the active geometry or mode is invalid.
//-------------------------------------------------------------------------------------------------
int32_t q9wdrv_get_pixel(const struct q9wdrv_fb *fb, int32_t x, int32_t y, uint32_t *out)
{
    uint32_t width;
    uint32_t ux;
    uint32_t uy;
    uint8_t *row;
    uint32_t shift;
    uint32_t off;
    uint32_t val;

    if (!fb || !fb->vram || x < 0 || y < 0) {
        return -(int32_t)Q9WDRV_ERR_PARAM;
    }
    uy = (uint32_t)y;
    ux = (uint32_t)x;
    if (uy >= fb->height) {
        return -(int32_t)Q9WDRV_ERR_PARAM;
    }
    width = q9wdrv_mode_width(fb->stride, fb->mode);
    if (width == 0U || ux >= width) {
        return -(int32_t)Q9WDRV_ERR_PARAM;
    }
    row = fb->vram + mul_u32(uy, fb->stride);

    if (fb->mode == Q9WDRV_MODE_INDEXED1) {
        shift = 7U - (ux & 7U);
        val = (uint32_t)((row[ux >> 3] >> shift) & 1U);
    } else if (fb->mode == Q9WDRV_MODE_INDEXED2) {
        shift = (3U - (ux & 3U)) << 1;
        val = (uint32_t)((row[ux >> 2] >> shift) & 3U);
    } else if (fb->mode == Q9WDRV_MODE_INDEXED4) {
        shift = (1U - (ux & 1U)) << 2;
        val = (uint32_t)((row[ux >> 1] >> shift) & 0x0FU);
    } else if (fb->mode == Q9WDRV_MODE_INDEXED8) {
        val = (uint32_t)row[ux];
    } else if (fb->mode == Q9WDRV_MODE_RGB565 || fb->mode == Q9WDRV_MODE_RGB555I) {
        off = ux << 1;
        val = ((uint32_t)row[off] << 8) | (uint32_t)row[off + 1U];
    } else if (fb->mode == Q9WDRV_MODE_RGB888) {
        off = (ux << 1) + ux;
        val = ((uint32_t)row[off] << 16) | ((uint32_t)row[off + 1U] << 8) | (uint32_t)row[off + 2U];
    } else {
        return -(int32_t)Q9WDRV_ERR_PARAM;
    }

    if (out) {
        *out = val;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9wdrv_plot_pixel
// Description:  Plot a single pixel with clipping and optional logic op / bitmask. Coordinates
//               outside the display or active clip rectangle are silently discarded.
//-------------------------------------------------------------------------------------------------
void q9wdrv_plot_pixel(const struct q9wdrv_fb *fb, const struct q9wdrv_plotter *st,
                      int32_t x, int32_t y, uint32_t color)
{
    uint32_t width;
    uint32_t ux;
    uint32_t uy;
    uint8_t *row;
    uint32_t shift;
    uint32_t mask;
    uint32_t off;
    uint32_t dst;
    uint32_t out;

    if (!fb || !fb->vram || x < 0 || y < 0) {
        return;
    }
    if (st && st->clip_on != 0U) {
        if (x < (int32_t)st->clip_x0 || x > (int32_t)st->clip_x1 ||
            y < (int32_t)st->clip_y0 || y > (int32_t)st->clip_y1) {
            return;
        }
    }
    uy = (uint32_t)y;
    ux = (uint32_t)x;
    if (uy >= fb->height) {
        return;
    }
    width = q9wdrv_mode_width(fb->stride, fb->mode);
    if (width == 0U || ux >= width) {
        return;
    }
    if (st && (st->lop != Q9WDRV_LOP_REPLACE || st->bmsk != 0U)) {
        dst = 0U;
        if (q9wdrv_get_pixel(fb, x, y, &dst) != 0) {
            return;
        }
        out = apply_lop(dst, color, st->bmsk, st->lop);
    } else {
        out = color;
    }

    row = fb->vram + mul_u32(uy, fb->stride);
    if (fb->mode == Q9WDRV_MODE_INDEXED1) {
        shift = 7U - (ux & 7U);
        mask = 1U << shift;
        row[ux >> 3] = (uint8_t)((row[ux >> 3] & ~mask) | ((out & 1U) << shift));
    } else if (fb->mode == Q9WDRV_MODE_INDEXED2) {
        shift = (3U - (ux & 3U)) << 1;
        mask = 3U << shift;
        row[ux >> 2] = (uint8_t)((row[ux >> 2] & ~mask) | ((out & 3U) << shift));
    } else if (fb->mode == Q9WDRV_MODE_INDEXED4) {
        shift = (1U - (ux & 1U)) << 2;
        mask = 0x0FU << shift;
        row[ux >> 1] = (uint8_t)((row[ux >> 1] & ~mask) | ((out & 0x0FU) << shift));
    } else if (fb->mode == Q9WDRV_MODE_INDEXED8) {
        row[ux] = (uint8_t)(out & 0xFFU);
    } else if (fb->mode == Q9WDRV_MODE_RGB565 || fb->mode == Q9WDRV_MODE_RGB555I) {
        off = ux << 1;
        row[off] = (uint8_t)((out >> 8) & 0xFFU);
        row[off + 1U] = (uint8_t)(out & 0xFFU);
    } else if (fb->mode == Q9WDRV_MODE_RGB888) {
        off = (ux << 1) + ux;
        row[off] = (uint8_t)((out >> 16) & 0xFFU);
        row[off + 1U] = (uint8_t)((out >> 8) & 0xFFU);
        row[off + 2U] = (uint8_t)(out & 0xFFU);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     q9wdrv_do_line
// Description:  Bresenham line from (draw_x, draw_y) by relative (dx, dy). Updates position to the
//               endpoint even if clipped. When omit_end != 0 (SS_Line_OE), skips the last pixel.
//-------------------------------------------------------------------------------------------------
void q9wdrv_do_line(const struct q9wdrv_fb *fb, struct q9wdrv_plotter *st,
                   int32_t dx, int32_t dy, int omit_end)
{
    int32_t x = (int32_t)st->draw_x;
    int32_t y = (int32_t)st->draw_y;
    int32_t dx_abs;
    int32_t dy_abs;
    int32_t dy_neg;
    int32_t sx;
    int32_t sy;
    int32_t err;
    int32_t steps;
    int32_t e2;

    st->draw_x = (int16_t)(x + dx);
    st->draw_y = (int16_t)(y + dy);

    if (dx >= 0) {
        dx_abs = dx;
        sx = 1;
    } else {
        dx_abs = -dx;
        sx = -1;
    }
    if (dy >= 0) {
        dy_abs = dy;
        sy = 1;
    } else {
        dy_abs = -dy;
        sy = -1;
    }
    dy_neg = -dy_abs;
    err = dx_abs + dy_neg;
    steps = (dx_abs >= dy_abs ? dx_abs : dy_abs) + (omit_end ? 0 : 1);

    while (steps > 0) {
        q9wdrv_plot_pixel(fb, st, x, y, st->fg_col);
        steps = steps - 1;
        if (steps == 0) break;
        e2 = err + err;
        if (e2 >= dy_neg) {
            err = err + dy_neg;
            x = x + sx;
        }
        if (e2 <= dx_abs) {
            err = err + dx_abs;
            y = y + sy;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     q9wdrv_do_rect
// Description:  Draw a rectangle outline (filled == 0) or filled rectangle (filled != 0) from
//               (draw_x, draw_y) by relative (dx, dy). Updates position to (draw_x+dx, draw_y+dy).
//-------------------------------------------------------------------------------------------------
void q9wdrv_do_rect(const struct q9wdrv_fb *fb, struct q9wdrv_plotter *st,
                   int32_t dx, int32_t dy, int filled)
{
    int32_t x0 = (int32_t)st->draw_x;
    int32_t y0 = (int32_t)st->draw_y;
    int32_t x1 = x0 + dx;
    int32_t y1 = y0 + dy;
    int32_t t;
    int32_t x;
    int32_t y;

    st->draw_x = (int16_t)x1;
    st->draw_y = (int16_t)y1;

    if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; }

    if (filled) {
        for (y = y0; y <= y1; y = y + 1) {
            for (x = x0; x <= x1; x = x + 1) {
                q9wdrv_plot_pixel(fb, st, x, y, st->fg_col);
            }
        }
        return;
    }

    for (x = x0; x <= x1; x = x + 1) {
        q9wdrv_plot_pixel(fb, st, x, y0, st->fg_col);
        if (y1 != y0) {
            q9wdrv_plot_pixel(fb, st, x, y1, st->fg_col);
        }
    }
    for (y = y0 + 1; y < y1; y = y + 1) {
        q9wdrv_plot_pixel(fb, st, x0, y, st->fg_col);
        if (x1 != x0) {
            q9wdrv_plot_pixel(fb, st, x1, y, st->fg_col);
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     q9wdrv_do_circle
// Description:  Midpoint circle centered at (draw_x, draw_y) with 8-way symmetry. Does NOT
//               modify (draw_x, draw_y), matching the OS-9 Windows Q9 window/graphics specification.
//-------------------------------------------------------------------------------------------------
void q9wdrv_do_circle(const struct q9wdrv_fb *fb, const struct q9wdrv_plotter *st, int32_t radius)
{
    int32_t cx = (int32_t)st->draw_x;
    int32_t cy = (int32_t)st->draw_y;
    int32_t x = 0;
    int32_t y = radius;
    int32_t d = 1 - radius;

    if (radius < 0) return;
    while (x <= y) {
        q9wdrv_plot_pixel(fb, st, cx + x, cy + y, st->fg_col);
        q9wdrv_plot_pixel(fb, st, cx - x, cy + y, st->fg_col);
        q9wdrv_plot_pixel(fb, st, cx + x, cy - y, st->fg_col);
        q9wdrv_plot_pixel(fb, st, cx - x, cy - y, st->fg_col);
        q9wdrv_plot_pixel(fb, st, cx + y, cy + x, st->fg_col);
        q9wdrv_plot_pixel(fb, st, cx - y, cy + x, st->fg_col);
        q9wdrv_plot_pixel(fb, st, cx + y, cy - x, st->fg_col);
        q9wdrv_plot_pixel(fb, st, cx - y, cy - x, st->fg_col);
        if (d >= 0) {
            d = d + ((x - y) << 1) + 5;
            y = y - 1;
        } else {
            d = d + (x << 1) + 3;
        }
        x = x + 1;
    }
}

#ifndef Q9WDRV_HOST_TEST

static uint8_t read_crtc(uint8_t reg)
{
    B(Q9WDRV_CRTC_BASE) = reg;
    return B(Q9WDRV_CRTC_BASE + 1U);
}

static void load_fb(uint32_t stat, struct q9wdrv_fb *fb)
{
    fb->vram = (uint8_t *)L(stat + Q9WDRV_V_PORT);
    fb->stride = (uint32_t)read_crtc((uint8_t)Q9WDRV_R_HDISP);
    fb->height = (uint32_t)read_crtc((uint8_t)Q9WDRV_R_VDISP);
    fb->mode = (uint32_t)read_crtc((uint8_t)Q9WDRV_R_VIDEOMODE);
}

static int16_t reg_s16(uint32_t regs, uint32_t off)
{
    return (int16_t)(L(regs + off) & 0xFFFFU);
}

static uint32_t reg_u32(uint32_t regs, uint32_t off)
{
    return L(regs + off);
}

static int32_t do_getstat(uint32_t stat, uint32_t code, uint32_t regs)
{
    struct q9wdrv_fb fb;
    uint32_t val = 0U;
    uint32_t out_ptr;
    int32_t rc;

    if ((code & 0xFFFFU) == Q9WDRV_SS_FBGETPX) {
        load_fb(stat, &fb);
        rc = q9wdrv_get_pixel(&fb, (int32_t)reg_s16(regs, R_D2),
                             (int32_t)reg_s16(regs, R_D3), &val);
        if (rc < 0) return rc;
        out_ptr = reg_u32(regs, R_D4);
        if (out_ptr != 0U) {
            L(out_ptr) = val;
        }
        L(regs + R_D1) = val;
        return 0;
    }
    return -(int32_t)Q9WDRV_ERR_UNKSVC;
}

static int32_t do_setstat(uint32_t stat, uint32_t code, uint32_t regs)
{
    struct q9wdrv_plotter *st = (struct q9wdrv_plotter *)(stat + Q9WDRV_STATE_OFF);
    struct q9wdrv_fb fb;
    uint32_t sc = code & 0xFFFFU;
    int32_t d2 = (int32_t)reg_s16(regs, R_D2);
    int32_t d3 = (int32_t)reg_s16(regs, R_D3);
    uint32_t d4;
    int16_t x0;
    int16_t y0;
    int16_t x1;
    int16_t y1;
    int16_t t;

    if (sc == Q9WDRV_SS_MOVE) {
        st->draw_x = (int16_t)d2;
        st->draw_y = (int16_t)d3;
        return 0;
    }
    if (sc == Q9WDRV_SS_MVREL) {
        st->draw_x = (int16_t)(st->draw_x + d2);
        st->draw_y = (int16_t)(st->draw_y + d3);
        return 0;
    }
    if (sc == Q9WDRV_SS_COLOR) {
        st->fg_col = reg_u32(regs, R_D2);
        st->bg_col = reg_u32(regs, R_D3);
        return 0;
    }
    if (sc == Q9WDRV_SS_LOG_OP) {
        st->bmsk = reg_u32(regs, R_D2);
        st->lop = (uint16_t)(reg_u32(regs, R_D3) & 0xFFFFU);
        return 0;
    }
    if (sc == Q9WDRV_SS_CLIP) {
        d4 = reg_u32(regs, R_D4);
        if (d4 == 0U) {
            st->clip_on = 0U;
            return 0;
        }
        x0 = (int16_t)d2;
        y0 = (int16_t)d3;
        x1 = (int16_t)W(d4);
        y1 = (int16_t)W(d4 + 2U);
        if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
        if (y0 > y1) { t = y0; y0 = y1; y1 = t; }
        st->clip_x0 = x0;
        st->clip_y0 = y0;
        st->clip_x1 = x1;
        st->clip_y1 = y1;
        st->clip_on = 1U;
        return 0;
    }

    load_fb(stat, &fb);
    if (sc == Q9WDRV_SS_POINT) {
        st->draw_x = (int16_t)(st->draw_x + d2);
        st->draw_y = (int16_t)(st->draw_y + d3);
        q9wdrv_plot_pixel(&fb, st, (int32_t)st->draw_x, (int32_t)st->draw_y, st->fg_col);
        return 0;
    }
    if (sc == Q9WDRV_SS_LINE) {
        q9wdrv_do_line(&fb, st, d2, d3, 0);
        return 0;
    }
    if (sc == Q9WDRV_SS_LINE_OE) {
        q9wdrv_do_line(&fb, st, d2, d3, 1);
        return 0;
    }
    if (sc == Q9WDRV_SS_RECT) {
        q9wdrv_do_rect(&fb, st, d2, d3, 0);
        return 0;
    }
    if (sc == Q9WDRV_SS_FILL) {
        q9wdrv_do_rect(&fb, st, d2, d3, 1);
        return 0;
    }
    if (sc == Q9WDRV_SS_CIRCLE) {
        q9wdrv_do_circle(&fb, st, d2);
        return 0;
    }
    return -(int32_t)Q9WDRV_ERR_UNKSVC;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9wdrv_entry
// Description:  Main C entry called from q9wdrv_68k_entry.a for all 6 OS-9 driver entries.
//-------------------------------------------------------------------------------------------------
int32_t q9wdrv_entry(uint32_t op, uint32_t pd, uint32_t stat, uint32_t code,
                    uint32_t proc, uint32_t regs, uint32_t glob)
{
    (void)pd;
    (void)proc;
    (void)glob;

    if (op == Q9WDRV_OP_INIT || op == Q9WDRV_OP_WRITE || op == Q9WDRV_OP_TERM) {
        return 0;
    }
    if (op == Q9WDRV_OP_READ) {
        return -(int32_t)Q9WDRV_ERR_EOF;
    }
    if (op == Q9WDRV_OP_GETSTAT) {
        return do_getstat(stat, code, regs);
    }
    if (op == Q9WDRV_OP_SETSTAT) {
        return do_setstat(stat, code, regs);
    }
    return -(int32_t)Q9WDRV_ERR_UNKSVC;
}

#endif
