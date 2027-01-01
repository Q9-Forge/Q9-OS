/* Characters beyond the 256 font slots of the original terminal.
 * Fonts append them in this order: U+00A0 to U+00FF, then wm_extra.
 * make_console_font.py reads the table below, so keep one definition. */
#ifndef Q9_WM_UNICODE_H
#define Q9_WM_UNICODE_H
#include <stdint.h>

enum { WM_SLOTS = 256, WM_LATIN_FIRST = 0xa0, WM_LATIN_LAST = 0xff,
       WM_LATIN = WM_LATIN_LAST - WM_LATIN_FIRST + 1 };
static const uint16_t wm_extra[] = {
    0x0152,0x0153,0x0160,0x0161,0x0178,0x017d,0x017e,0x2013,
    0x2014,0x2018,0x2019,0x201a,0x201c,0x201d,0x201e,0x2020,
    0x2022,0x2026,0x2030,0x2039,0x203a,0x20ac,0x2122,0x2190,
    0x2191,0x2192,0x2193,0x2194,0x2212,0x2248,0x2260,0x2264,
    0x2265,0x2580,0x2584,0x2588,0x2591,0x2592,0x2593,0x25a0,
    0x25b2,0x25bc,0x25cf,
};
enum { WM_EXTRA = sizeof(wm_extra) / sizeof(wm_extra[0]), WM_GLYPHS = WM_SLOTS + WM_LATIN + WM_EXTRA };

/* U+2500 to U+257F as strokes from the center: 1 up, 2 down, 4 left, 8 right.
 * Every weight and dash style shares one line. Diagonals have no stroke.
 * A cell stores them as WM_STROKES plus the directions, above any font slot. */
enum { WM_BOX_FIRST = 0x2500, WM_BOX_LAST = 0x257f };
enum { WM_STROKE_N = 1, WM_STROKE_S = 2, WM_STROKE_W = 4, WM_STROKE_E = 8, WM_STROKES = 0x8000 };
static const uint8_t wm_box[] = {
    12,12,3,3,12,12,3,3,12,12,3,3,10,10,10,10,
    6,6,6,6,9,9,9,9,5,5,5,5,11,11,11,11,
    11,11,11,11,7,7,7,7,7,7,7,7,14,14,14,14,
    14,14,14,14,13,13,13,13,13,13,13,13,15,15,15,15,
    15,15,15,15,15,15,15,15,15,15,15,15,12,12,3,3,
    12,3,10,10,10,6,6,6,9,9,9,5,5,5,11,11,
    11,7,7,7,14,14,14,13,13,13,15,15,15,10,6,5,
    9,0,0,0,4,1,8,2,4,1,8,2,12,3,12,3,
};
#endif
