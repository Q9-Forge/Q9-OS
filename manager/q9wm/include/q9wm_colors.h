//-------------------------------------------------------------------------------------------------
// File:         q9wm_colors.h
//
// Description:  Standard Q9-Forge palette indices and RGB color helper macros for q9wm / q9wdrv.
// Owner:        afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//-------------------------------------------------------------------------------------------------

#ifndef Q9WM_COLORS_H
#define Q9WM_COLORS_H

#include <stdint.h>

// Standard 16-color palette indices (4-bit / 8-bit indexed modes)
#define Q9COL_BLACK             0U
#define Q9COL_BLUE              1U
#define Q9COL_GREEN             2U
#define Q9COL_CYAN              3U
#define Q9COL_RED               4U
#define Q9COL_MAGENTA           5U
#define Q9COL_BROWN             6U
#define Q9COL_LIGHT_GRAY        7U
#define Q9COL_DARK_GRAY         8U
#define Q9COL_LIGHT_BLUE        9U
#define Q9COL_LIGHT_GREEN       10U
#define Q9COL_LIGHT_CYAN        11U
#define Q9COL_LIGHT_RED         12U
#define Q9COL_LIGHT_MAGENTA     13U
#define Q9COL_YELLOW            14U
#define Q9COL_WHITE             15U

// Direct color packing helpers
#define Q9COL_RGB565(r, g, b) \
    ((uint16_t)((((uint16_t)(r) & 0xF8U) << 8) | (((uint16_t)(g) & 0xFCU) << 3) | (((uint16_t)(b) & 0xF8U) >> 3)))

#define Q9COL_RGB888(r, g, b) \
    ((((uint32_t)(r) & 0xFFU) << 16) | (((uint32_t)(g) & 0xFFU) << 8) | ((uint32_t)(b) & 0xFFU))

#endif
