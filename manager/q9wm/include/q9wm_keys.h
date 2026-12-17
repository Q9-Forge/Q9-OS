//-------------------------------------------------------------------------------------------------
// File:         q9wm_keys.h
//
// Description:  Standard Q9-Forge control and special key codes for q9wm / q9kbd.
// Owner:        afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//-------------------------------------------------------------------------------------------------

#ifndef Q9WM_KEYS_H
#define Q9WM_KEYS_H

#define Q9KEY_CTRL_C            0x03U
#define Q9KEY_CTRL_D            0x04U
#define Q9KEY_CTRL_E            0x05U
#define Q9KEY_BS                0x08U
#define Q9KEY_TAB               0x09U
#define Q9KEY_LF                0x0AU
#define Q9KEY_CR                0x0DU
#define Q9KEY_ESC               0x1BU
#define Q9KEY_SPACE             0x20U
#define Q9KEY_DEL               0x7FU

// Function keys (0x80..0x8B convention)
#define Q9KEY_F1                0x80U
#define Q9KEY_F2                0x81U
#define Q9KEY_F3                0x82U
#define Q9KEY_F4                0x83U
#define Q9KEY_F5                0x84U
#define Q9KEY_F6                0x85U
#define Q9KEY_F7                0x86U
#define Q9KEY_F8                0x87U
#define Q9KEY_F9                0x88U
#define Q9KEY_F10               0x89U
#define Q9KEY_F11               0x8AU
#define Q9KEY_F12               0x8BU

// Navigation keys
#define Q9KEY_UP                0x90U
#define Q9KEY_DOWN              0x91U
#define Q9KEY_LEFT              0x92U
#define Q9KEY_RIGHT             0x93U
#define Q9KEY_HOME              0x94U
#define Q9KEY_END               0x95U
#define Q9KEY_PGUP              0x96U
#define Q9KEY_PGDN              0x97U

#endif
