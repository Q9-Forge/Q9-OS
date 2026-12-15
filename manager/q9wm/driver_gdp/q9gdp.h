//-------------------------------------------------------------------------------------------------
// File:         q9gdp.h
//
// Description:  Constants and state layout for the portable C GDP-compatible framebuffer driver
//               (q9gdp). Ported from the 68k assembly driver gdp.a (5.29) and extended with
//               Rect, Fill, Clip, Line_OE, and Log_Op per the VCS OS-9 Windows V3.3 GDP protocol.
// Owner:        afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//-------------------------------------------------------------------------------------------------

#ifndef Q9GDP_H
#define Q9GDP_H

#include <stdint.h>

// OS-9 / Q9 error codes
#define Q9GDP_ERR_UNKSVC    0x00D0      // unknown status code (E$UnkSvc)
#define Q9GDP_ERR_EOF       0x00D3      // end of file (E$EOF)
#define Q9GDP_ERR_PARAM     0x00E1      // invalid parameter / coordinate (E$Param)

// MC6845 / Q9 VideoClk registers (MMIO at 0xFFFFA000 on 68k)
#define Q9GDP_CRTC_BASE     0xFFFFA000U
#define Q9GDP_R_HDISP       1U          // bytes per scanline (stride)
#define Q9GDP_R_VDISP       6U          // height in pixels
#define Q9GDP_R_VIDEOMODE   18U         // video mode 0..6

// Video modes (matching Q9-Flux / Q9-Ink)
#define Q9GDP_MODE_INDEXED1 0U
#define Q9GDP_MODE_INDEXED2 1U
#define Q9GDP_MODE_INDEXED4 2U
#define Q9GDP_MODE_INDEXED8 3U
#define Q9GDP_MODE_RGB565   4U
#define Q9GDP_MODE_RGB555I  5U
#define Q9GDP_MODE_RGB888   6U

// GDP SetStat plot codes (0x140 block, VCS OS-9 Windows V3.3)
#define Q9GDP_SS_MOVE       0x0141U     // D2=x, D3=y (absolute)
#define Q9GDP_SS_POINT      0x0142U     // D2=dx, D3=dy (relative, plot & update pos)
#define Q9GDP_SS_LINE       0x0143U     // D2=dx, D3=dy (Bresenham, update pos)
#define Q9GDP_SS_RECT       0x0144U     // D2=dx, D3=dy (outline, update pos)
#define Q9GDP_SS_CIRCLE     0x0145U     // D2=radius (center at DrawX/Y, pos unchanged)
#define Q9GDP_SS_COLOR      0x0148U     // D2=fg, D3=bg
#define Q9GDP_SS_LOG_OP     0x014AU     // D2=bitmask, D3=lop (2=AND, 6=XOR, 7=OR, else Replace)
#define Q9GDP_SS_FILL       0x014CU     // D2=dx, D3=dy (filled rect, update pos)
#define Q9GDP_SS_CLIP       0x014DU     // D2=x0, D3=y0, D4=&{int16_t x1, y1}
#define Q9GDP_SS_MVREL      0x0155U     // D2=dx, D3=dy (relative move)
#define Q9GDP_SS_LINE_OE    0x0159U     // D2=dx, D3=dy (line omitting final pixel, update pos)

// Q9 GetStat extension
#define Q9GDP_SS_FBGETPX    0x1000U     // D2=x, D3=y, D4=&uint32_t out (or D1 on legacy)

// Logic operations (SS_Log_Op)
#define Q9GDP_LOP_REPLACE   0U
#define Q9GDP_LOP_AND       2U
#define Q9GDP_LOP_XOR       6U
#define Q9GDP_LOP_OR        7U

// Driver entry numbers (q9gdp_68k_entry.a)
#define Q9GDP_OP_INIT       0U
#define Q9GDP_OP_READ       1U
#define Q9GDP_OP_WRITE      2U
#define Q9GDP_OP_GETSTAT    3U
#define Q9GDP_OP_SETSTAT    4U
#define Q9GDP_OP_TERM       5U

// Device static storage layout:
// Bytes 0x00..0x3F are reserved for the OS-9 SCF/device header (V_PORT at offset 0).
// Plotter state starts at offset 0x40.
#define Q9GDP_V_PORT        0x00U
#define Q9GDP_STATE_OFF     0x40U

struct q9gdp_plotter {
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
struct q9gdp_fb {
    uint8_t *vram;
    uint32_t stride;
    uint32_t height;
    uint32_t mode;
};

uint32_t q9gdp_mode_width(uint32_t stride, uint32_t mode);
void q9gdp_plot_pixel(const struct q9gdp_fb *fb, const struct q9gdp_plotter *st,
                      int32_t x, int32_t y, uint32_t color);
int32_t q9gdp_get_pixel(const struct q9gdp_fb *fb, int32_t x, int32_t y, uint32_t *out);
void q9gdp_do_line(const struct q9gdp_fb *fb, struct q9gdp_plotter *st,
                   int32_t dx, int32_t dy, int omit_end);
void q9gdp_do_rect(const struct q9gdp_fb *fb, struct q9gdp_plotter *st,
                   int32_t dx, int32_t dy, int filled);
void q9gdp_do_circle(const struct q9gdp_fb *fb, const struct q9gdp_plotter *st, int32_t radius);

#ifndef Q9GDP_HOST_TEST
int32_t q9gdp_entry(uint32_t op, uint32_t pd, uint32_t stat, uint32_t code,
                    uint32_t proc, uint32_t regs, uint32_t glob);
#endif

#endif
