//-------------------------------------------------------------------------------------------------
// File:         q9wm_abi.h
//
// Description:  Public Q9-Forge protocol header for the window file manager (q9wm), keyboard
//               reader (q9kbd), graphics driver (q9wdrv), and user-space graphics programs.
//               Clean-room Q9-Forge header binary-compatible with the OS-9 Windows /
//               Q9 window/graphics status code numbers and descriptor conventions.
// Owner:        afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//-------------------------------------------------------------------------------------------------

#ifndef Q9WM_ABI_H
#define Q9WM_ABI_H

#include <stdint.h>

//-------------------------------------------------------------------------------------------------
// Error codes
//-------------------------------------------------------------------------------------------------
#define Q9WM_ERR_BMODE          0x00CB      // bad access mode
#define Q9WM_ERR_UNKSVC         0x00D0      // unknown service or status code
#define Q9WM_ERR_EOF            0x00D3      // end of file
#define Q9WM_ERR_BPNAM          0x00D7      // bad path name
#define Q9WM_ERR_PARAM          0x00E1      // invalid parameter / coordinate
#define Q9WM_ERR_BNAM           0x00EB      // bad name
#define Q9WM_ERR_NOTRDY         0x00F6      // no input ready
#define Q9WM_ERR_DEVBSY         0x00FA      // device busy
#define Q9WM_ERR_NO_BITMAP      0x4004      // bitmap table full
#define Q9WM_ERR_BM_EXISTS      0x4100      // bitmap with this name already exists
#define Q9WM_ERR_BM_NOTFOUND    0x4102      // bitmap not found

//-------------------------------------------------------------------------------------------------
// Standard SCF / IOMan status codes used by q9wm
//-------------------------------------------------------------------------------------------------
#define Q9WM_SS_OPT             0x0000U     // get/set path options
#define Q9WM_SS_READY           0x0001U     // check input availability
#define Q9WM_SS_FD              0x000FU     // get file descriptor (pseudo-FD for bitmap)
#define Q9WM_SS_SSIG            0x001AU     // send signal on data ready
#define Q9WM_SS_RELEA           0x001BU     // release device / signal
#define Q9WM_SS_FDINF           0x0020U     // get file descriptor info by index
#define Q9WM_SS_OPEN            0x002AU     // notify driver of path open
#define Q9WM_SS_CLOSE           0x002BU     // notify driver of path close

//-------------------------------------------------------------------------------------------------
// Window & bitmap management SetStat codes (0x100 block)
//-------------------------------------------------------------------------------------------------
#define Q9WM_SS_CRBM            0x0100U     // create bitmap
#define Q9WM_SS_RMBM            0x0101U     // remove bitmap
#define Q9WM_SS_OWND            0x0102U     // open window
#define Q9WM_SS_CWND            0x0103U     // close window
#define Q9WM_SS_TWND            0x0104U     // bring window to top (focus)
#define Q9WM_SS_BWND            0x0105U     // send window to back
#define Q9WM_SS_RWND            0x0106U     // rotate background windows
#define Q9WM_SS_MWND            0x0107U     // move / resize window
#define Q9WM_SS_SCRF            0x0108U     // set scroll frame
#define Q9WM_SS_FONT            0x0109U     // define font
#define Q9WM_SS_SETKEY          0x010AU     // detach keyboard device (A0 = 0); a name: UnkSvc

// Driver configuration SetStat codes (0x10B block)
#define Q9WM_SS_MCMODE          0x010BU     // mouse cursor mode / pattern
#define Q9WM_SS_CMODE           0x010CU     // text cursor mode / pattern
#define Q9WM_SS_MSENS           0x010DU     // mouse sensitivity
#define Q9WM_SS_DCTIME          0x010EU     // double-click interval
#define Q9WM_SS_CLUT            0x010FU     // set single CLUT entry (D2=idx, D3=0x00RRGGBB)
#define Q9WM_SS_CLUTALL         0x0110U     // set full 256-entry CLUT (D4=768-byte RGB ptr)
#define Q9WM_SS_MSIG            0x0118U     // signal on mouse event
#define Q9WM_SS_SETFKEYS        0x011AU     // set function-key table
#define Q9WM_SS_SHUTTIME        0x011BU     // set screen blank timeout

//-------------------------------------------------------------------------------------------------
// Q9 graphics plotter / drawing SetStat codes (0x140 block)
//-------------------------------------------------------------------------------------------------
#define Q9WDRV_SS_EXEC           0x0140U     // execute command list
#define Q9WDRV_SS_MOVE           0x0141U     // D2=x, D3=y (absolute move)
#define Q9WDRV_SS_POINT          0x0142U     // D2=dx, D3=dy (relative point, updates pos)
#define Q9WDRV_SS_LINE           0x0143U     // D2=dx, D3=dy (Bresenham line, updates pos)
#define Q9WDRV_SS_RECT           0x0144U     // D2=dx, D3=dy (outline rect, updates pos)
#define Q9WDRV_SS_CIRCLE         0x0145U     // D2=radius (center at DrawX/Y, pos unchanged)
#define Q9WDRV_SS_ARC_IN         0x0146U     // inclusive arc
#define Q9WDRV_SS_ARC_EX         0x0147U     // exclusive arc
#define Q9WDRV_SS_COLOR          0x0148U     // D2=fg, D3=bg
#define Q9WDRV_SS_TEXTURE        0x0149U     // fill texture
#define Q9WDRV_SS_LOG_OP         0x014AU     // D2=bitmask, D3=lop (2=AND, 6=XOR, 7=OR, else Replace)
#define Q9WDRV_SS_TMVABS         0x014BU     // text cursor absolute position
#define Q9WDRV_SS_FILL           0x014CU     // D2=dx, D3=dy (filled rect, updates pos)
#define Q9WDRV_SS_CLIP           0x014DU     // D2=x0, D3=y0, D4=&{int16_t x1, y1} (0=off)
#define Q9WDRV_SS_TBCOL          0x014EU     // text background color
#define Q9WDRV_SS_TFCOL          0x014FU     // text foreground color
#define Q9WDRV_SS_TCCOL          0x0150U     // text clear color
#define Q9WDRV_SS_TORIENT        0x0151U     // text orientation
#define Q9WDRV_SS_TSPACE         0x0152U     // character spacing
#define Q9WDRV_SS_STRING         0x0153U     // draw string
#define Q9WDRV_SS_ENPICK         0x0154U     // enable pick mode
#define Q9WDRV_SS_MVREL          0x0155U     // D2=dx, D3=dy (relative move)
#define Q9WDRV_SS_CHLOP          0x0156U     // text logic op
#define Q9WDRV_SS_BLT_EO         0x0157U     // opaque block transfer
#define Q9WDRV_SS_BLT_ET         0x0158U     // transparent block transfer
#define Q9WDRV_SS_LINE_OE        0x0159U     // D2=dx, D3=dy (line omitting final pixel)
#define Q9WDRV_SS_FSTRING        0x015AU     // fast string draw

//-------------------------------------------------------------------------------------------------
// Query GetStat codes (0x200 block) and Q9-specific extensions
//-------------------------------------------------------------------------------------------------
#define Q9WM_SS_BMINFO          0x0200U     // get bitmap descriptor
#define Q9WM_SS_WDINFO          0x0201U     // get window descriptor
#define Q9WM_SS_GETWID          0x0202U     // get window ID at (x, y)
#define Q9WM_SS_COMINFO         0x0203U     // get common graphics info
#define Q9WM_SS_GETBMID         0x0204U     // get bitmap ID of window
#define Q9WM_SS_MREAD           0x0205U     // wait for keyboard/mouse event
#define Q9WM_SS_MOUSE           0x0206U     // poll mouse state
#define Q9WM_SS_MAXBPP          0x020CU     // maximum supported bits per pixel
#define Q9WM_SS_GETFKEYS        0x020DU     // read function-key table
#define Q9WM_SS_KBDPATH         0x0226U     // q9kbd hands over its keyboard path (Q9 extension)
#define Q9WM_SS_KEYIN           0x0227U     // q9kbd passes one key in D2 (Q9 extension)
#define Q9WDRV_SS_FBGETPX        0x1000U     // Q9 extension: read pixel at (D2, D3) -> *(uint32_t *)D4

//-------------------------------------------------------------------------------------------------
// Video modes, logic operations, and focus modes
//-------------------------------------------------------------------------------------------------
#define Q9WDRV_MODE_INDEXED1     0U
#define Q9WDRV_MODE_INDEXED2     1U
#define Q9WDRV_MODE_INDEXED4     2U
#define Q9WDRV_MODE_INDEXED8     3U
#define Q9WDRV_MODE_RGB565       4U
#define Q9WDRV_MODE_RGB555I      5U
#define Q9WDRV_MODE_RGB888       6U

#define Q9WDRV_LOP_REPLACE       0U
#define Q9WDRV_LOP_AND           2U
#define Q9WDRV_LOP_XOR           6U
#define Q9WDRV_LOP_OR            7U

#define Q9WM_FOCUS_FIXED        (-1)        // keyboard focus permanently enabled
#define Q9WM_FOCUS_OFF          0           // switch character toggles, initially off
#define Q9WM_FOCUS_ON           1           // switch character toggles, initially on

//-------------------------------------------------------------------------------------------------
// Shared parameter structures
//-------------------------------------------------------------------------------------------------
struct q9wm_crbm_param {
    uint16_t cols;
    uint16_t rows;
    uint16_t bpp;
    char name[32];
};

struct q9wm_clip_end {
    int16_t x1;
    int16_t y1;
};

#endif
