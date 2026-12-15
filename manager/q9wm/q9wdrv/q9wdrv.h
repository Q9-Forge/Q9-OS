//-------------------------------------------------------------------------------------------------
// File:         q9wdrv.h
//
// Description:  Driver-internal constants and state layout for the portable C window/framebuffer
//               graphics driver (q9wdrv). Public protocol codes come from ../include/q9wm_abi.h.
// Owner:        afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//-------------------------------------------------------------------------------------------------

#ifndef Q9WDRV_H
#define Q9WDRV_H

#include <stdint.h>
#include "../include/q9wm_abi.h"

// Error aliases mapped to q9wm_abi.h
#define Q9WDRV_ERR_UNKSVC    Q9WM_ERR_UNKSVC
#define Q9WDRV_ERR_EOF       Q9WM_ERR_EOF
#define Q9WDRV_ERR_PARAM     Q9WM_ERR_PARAM

// MC6845 / Q9 VideoClk registers (MMIO at 0xFFFFA000 on 68k)
#define Q9WDRV_CRTC_BASE     0xFFFFA000U
#define Q9WDRV_R_HDISP       1U          // bytes per scanline (stride)
#define Q9WDRV_R_VDISP       6U          // height in pixels
#define Q9WDRV_R_VIDEOMODE   18U         // video mode 0..6

// Driver entry numbers (q9wdrv_68k_entry.a)
#define Q9WDRV_OP_INIT       0U
#define Q9WDRV_OP_READ       1U
#define Q9WDRV_OP_WRITE      2U
#define Q9WDRV_OP_GETSTAT    3U
#define Q9WDRV_OP_SETSTAT    4U
#define Q9WDRV_OP_TERM       5U

// Device static storage layout:
// Bytes 0x00..0x3F are reserved for the OS-9 SCF/device header (V_PORT at offset 0).
// Plotter state starts at offset 0x40.
#define Q9WDRV_V_PORT        0x00U
#define Q9WDRV_STATE_OFF     0x40U

struct q9wdrv_plotter {
    int16_t draw_x;
    int16_t draw_y;
    uint32_t fg_col;
    uint32_t bg_col;
    uint32_t bmsk;
    uint16_t lop;
    uint16_t clip_on;
    int16_t clip_x0;
    int16_t clip_y0;
    int16_t clip_x1;
    int16_t clip_y1;
};

// Portable core API (used by both the 68k driver entry and host unit tests)
struct q9wdrv_fb {
    uint8_t *vram;
    uint32_t stride;
    uint32_t height;
    uint32_t mode;
};

uint32_t q9wdrv_mode_width(uint32_t stride, uint32_t mode);
void q9wdrv_plot_pixel(const struct q9wdrv_fb *fb, const struct q9wdrv_plotter *st,
                      int32_t x, int32_t y, uint32_t color);
int32_t q9wdrv_get_pixel(const struct q9wdrv_fb *fb, int32_t x, int32_t y, uint32_t *out);
void q9wdrv_do_line(const struct q9wdrv_fb *fb, struct q9wdrv_plotter *st,
                   int32_t dx, int32_t dy, int omit_end);
void q9wdrv_do_rect(const struct q9wdrv_fb *fb, struct q9wdrv_plotter *st,
                   int32_t dx, int32_t dy, int filled);
void q9wdrv_do_circle(const struct q9wdrv_fb *fb, const struct q9wdrv_plotter *st, int32_t radius);

#ifndef Q9WDRV_HOST_TEST
int32_t q9wdrv_entry(uint32_t op, uint32_t pd, uint32_t stat, uint32_t code,
                    uint32_t proc, uint32_t regs, uint32_t glob);
#endif

#endif
