//-------------------------------------------------------------------------------------------------
// File:         q9wm_mouse.h
//
// Description:  Q9-Forge mouse button flags and event state structure for q9wm / q9wdrv.
// Owner:        afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//-------------------------------------------------------------------------------------------------

#ifndef Q9WM_MOUSE_H
#define Q9WM_MOUSE_H

#include <stdint.h>

#define Q9MOUSE_BTN_LEFT        0x01U
#define Q9MOUSE_BTN_RIGHT       0x02U
#define Q9MOUSE_BTN_MIDDLE      0x04U

struct q9wm_mouse_state {
    int16_t x;
    int16_t y;
    uint16_t buttons;
    uint16_t window_id;
};

#endif
