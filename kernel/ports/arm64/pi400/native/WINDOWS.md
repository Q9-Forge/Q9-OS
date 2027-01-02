# Pi 400 text and graphics windows

The Pi boots to a single full-screen **80×24** HDMI shell on `/term`.
`/w1` is an alias for that terminal. The CR-terminated `/dd/startup`
starts only the independent USB serial shell on `/t0` for updates.

To open a four-pane layout with interactive shells, run these commands
once after boot from `/term` or USB serial.

```sh
wgrid
q9sh <>>>/w2 &
q9sh <>>>/w3 &
q9sh <>>>/w4 &
```

The extra shells are optional. The demos can write to panes without
shells. Press Alt-F1 to return to `/term` and Alt-8 for full-screen 80×24.

## Window lifetime

An open path keeps the device alive. With no other paths or attachments,
`mdir >/w4` opens the pane, writes the listing and removes it immediately.
To read the output after the command exits, run

```sh
iniz w4
mdir >/w4
deiniz /w4
```

`iniz /w4` and `iniz w4` each add one persistent attachment. Each needs a
matching `deiniz`. The demo scripts use `iniz -k` to ensure an attachment
exists without adding another on repeated runs. After `wgrid`, run
`deiniz w2 w3 w4` to release those attachments. A running shell or game
keeps its pane until its final path closes. The primary console stays attached.

## Selecting a free window

`/w` selects the first installed, unused device in its descriptor's candidate
list. The Pi build lists `/w2` through `/w7` in numeric order. The primary shell
keeps `/term` and its alias `/w1`. To start a shell on the next free device,
run `q9sh <>>>/w &`. Each separate open selects again. A duplicate or an
inherited path keeps its device busy until the last reference closes.
An explicit attachment also reserves its device. With all six candidates
busy, the driver selects the first unused number from `/w8` through `/w24`.
The selector reuses an idle descriptor or asks the kernel to register a
new one. Created descriptors stay in `mdir` until reboot, even with zero
links. A direct open of a missing descriptor returns error 221 (module
not found).

From a fresh boot, try:

```
mdir>/w8
iniz w2 w3 w4 w5 w6 w7
iniz w
mdir
mdir>/w8
deiniz w8
mdir
mdir>/w8
deiniz w2 w3 w4 w5 w6 w7
```

The first redirection fails. The wildcard attachment creates `w8`, making
the second redirection succeed. With no open paths, `deiniz w8` closes
the window and releases its device state. The descriptor remains, so the
third redirection opens a temporary window that closes when `mdir` exits.
After all 23 redirectable devices are busy, another open returns error 221.
The renderer reserves capacity for 24 windows. Alt-M uses six columns
when the highest active number exceeds 20.

The selector follows [NitrOS-9 CoWin SS.Open](https://github.com/nitros9project/nitros9/blob/96f1dd32c26921731921c0941e252a1353636237/level2/coco3/modules/cowin.asm#L2367-L2440).
The driver chooses among candidates using IOMan's availability callback.
SCF copies the chosen descriptor's path defaults on open. Echo and other
path options belong to each open path. Display state belongs to the device.

`display 1b 24` ends the current display, including its overlays. The next
output recreates the window using the defaults packaged from `term.json`
or `windows.json`. The shell, SCF options and shared GP buffers survive.
The Pi defaults use 80×24 on the primary and bordered grid positions on
the other devices. Type 255 means a rectangle on the native grid. Font
zero follows the default family. Pointer 52225 selects CC/01.

## Game overview

Run `allgames` once from a fresh Q9-Games distribution. The procedure
starts each packaged game in its own numbered window. The full collection
uses /w2 through /w19. /w1 stays available as the HDMI shell and /w20
shows navigation keys. Type `gamestack` or press Alt-S for a cascade.
Use `window /w1 mosaic` or Alt-M to return to the
overview without starting duplicate processes. Select a game by clicking
its pane or using Ctrl-Left and Ctrl-Right. Alt-Enter toggles full screen.
Use Alt-F1 to select the shell. From serial, `window /w15 select` focuses
a specific game and `window /w15 title NAME` sets its title.

The 20 panes occupy five columns by four rows. WINMAN reserves about
3.70 MiB of private state including the four overflow panes. Each attached SCF console also gets its own
path table. The Pi process limit is 32. Four-pane demos still use /w1
through /w4. Changing layouts does not stop games.

## Try the procedures

After [installing the complete SD build](INSTALL.md), run the following
commands one at a time. They are Q9 procedure files in `/dd/SCRIPTS`. The default shell search path includes this directory. Run them
from the serial shell to keep the controlling prompt visible, or use the
HDMI shell on `/w1`. Press Return to refresh a cleared prompt on another
pane. The procedures change screen contents and layouts without starting
more shells.

| Command | Expected HDMI result |
| --- | --- |
| `wgfx` | Mixed grid with text controls, a 16-color lighthouse scene and a 256-color Mandelbrot set. |
| `wcheck` | Four panes showing text attributes, overlay removal, three copies of COPY and outlined filled shapes. |
| `wwild` | Two lines in the first free window, normally the upper right. |
| `wdefault` | A temporary red window disappears and all three secondary windows return to their descriptor positions. |
| `wover` | Two nested overlays disappear. A magenta working area remains on blue. |
| `wdraw` | Three copies of a green square with a white X and a yellow circle on the fourth pane. |
| `wlayer` | Nested pixel overlays. Close the remaining overlay with `display 1b 23 <>/w1` to reveal the ellipse. |
| `wplot` | Full-screen graphics with bold and proportional text. Use `w80` to return to text. |
| `wansi`, `wnoansi` | Switch ANSI and UTF-8 on or off for the window that runs the command. |
| `wprotect` | The second pane stays at upper right when asked to overlap the protected first pane. |
| `wgrid` | Four labeled panes with navy, dark green, burgundy and purple backgrounds. Use Alt-F1 through Alt-F4 to select a pane. |
| `wscroll` | 30 numbered lines scroll in the second pane. The message in the first stays in place. |
| `whoriz` | Two full-width panes, top and bottom. |
| `wvert` | Two full-height panes, left and right. |
| `wdev` | A command pane, process listing and wide memory report. |
| `wstack` | Four overlapping windows. Switch focus to bring one to the front. |
| `w40`, `w80`, `w128` | Borderless full screen at 40×24, 80×24 or 128×48. |
| `wcolors` | 80-column sample of colors, reverse video, underline and blink. |
| `wreset` | Reset colors and attributes, clear all four panes and select the first. |

The four grid panes each occupy 64×24 cells including a one-cell border,
leaving **62×22** for text. The 40×24 and 80×24 modes use the entire text
area. The Pi video driver requests a 1920×1080 framebuffer, with a 1024×768
fallback if firmware rejects it. At 1080p the 40- and 80-column modes use
the full framebuffer. At 1080p the 80-column console uses 24×45 glyphs,
and the 40-column console doubles those glyphs horizontally. The 128×48
desktop uses native 15×22 glyphs with 12 pixels of padding above and below. At 1024×768 the driver uses 24×32, 12×32 and 8×16
bitmap fonts at their native sizes for 40, 80 and 128 columns. The first two
modes leave 32 pixels on each side. Each glyph stores two bits of coverage per pixel so its edges
blend with the cell background. The fonts are generated offline with `driver/video/winman/fonts/make_console_font.py`.
Switching column modes keeps the HDMI signal unchanged. Resizing clips
existing lines and keeps the cursor inside the available text grid. It does not reflow text. Programs with wide tables work best maximized.

## ANSI sequences and UTF-8

Every text window reads ANSI control sequences and UTF-8 next to the Level 2
codes. `man`, `clear`, `qe` and other programs written for a remote terminal
work on the local display without changes. SSH and serial sessions do not
pass through WINMAN, so the terminal at the other end stays in charge there.

| Sequences | Effect |
|---|---|
| CSI A–H, a, d, e, f, \`, I, Z, s, u, ESC 7, ESC 8 | Move, save and restore the cursor. |
| CSI J, K, X, @, P, L, M, b | Erase, insert, delete and repeat. |
| CSI r, S, T, ESC D, ESC E, ESC M | Set a scroll region and scroll it. |
| CSI m | Bold, dim, underline, blink, reverse, 16 colors. 256 and RGB colors use the nearest of the 16. |
| CSI 5n, 6n, c, 18t | Reply with status, cursor position, type or window size. |
| CSI ?7, ?25 h or l | Automatic wrap and cursor visibility. |

Other sequences are consumed without output. There is no alternate screen
and no mouse reporting. CSI 0m returns to the colors the window had before.

Text covers U+00A0–U+00FF, common punctuation, the euro sign, arrows, blocks
and box drawing. Lines connect at any font size. Other characters show as
a question mark. Bytes that are not valid UTF-8 keep their WildBits symbol.

The cursor stays on a full line until the next character arrives, so text in
the bottom-right cell does not scroll the screen.

Run `wnoansi` to give a window exactly the behavior of earlier releases, for
programs that print bytes above 127 as symbols. Run `wansi` to switch back.
They send `05 25 00` and `05 25 01`. Closing a window restores the default.
Graphics windows and windows in terminal mode (`05 24 01`) read Level 2
codes only.

## Keyboard

Display bytes `05 24 01` enable terminal rendering for the current window.
The application controls wrapping, including the bottom-right cell. F1–F4
send SS3 P–S and F5–F12 send numbered CSI sequences. Send `05 24 00` to
restore automatic wrapping, colors, text style and cursor visibility.

For each WINMAN window, `I$GetStt` with `Q9A_SS_READY` reports the number of
queued bytes without consuming them. An escape sequence can span several
bytes. An empty queue returns -246. Use `I$Read` to consume the bytes.

| Keys | Action |
| --- | --- |
| Alt-F1 through Alt-F4 | Focus a pane. In split layouts, F1/F2 and F3/F4 select the two pairs. |
| Ctrl-Right or Clear | Next window, wrapping from 4 to 1 |
| Ctrl-Left or Shift-Clear | Previous window, wrapping from 1 to 4 |
| Alt-Tab or Alt-Shift-Tab | Next or previous window |
| Alt-arrows | Move focus in the grid or switch the split pane |
| Alt-T | Abort a partial graphics transfer and return the focused pane to text |
| Alt-Enter | Maximize or restore |
| Alt-G, Alt-H, Alt-V, Alt-D | Grid, horizontal split, vertical split, development layout |
| Alt-4, Alt-8, Alt-1 | 40, 80 or 128 columns, full screen |

## Commands and output bytes

`window /w2 select` changes focus. `window /w1 size` prints usable columns and
rows via I$GetStt (`Q9A_SS_WSIZE`, columns in the low 16 bits). Use
`window /w1 12 4 80 24` to place and clear a window at zero-based column
12, row 4 with an 80×24 outer rectangle. A window must fit within the
native grid. A layout command such as `window /w1 grid` restores tiling.

`display` writes hexadecimal bytes with I$Write. Use an explicit path from
serial, e.g. `display 1b 32 02 1b 33 00 0c <>/w2`. Each window has its own
parser, 16 palette slots, cursor and keyboard queue. Send a complete
sequence in one write when multiple processes share a window.

| Hex bytes | Meaning |
| --- | --- |
| 01, 02 x y | Home, or move to column and row encoded with a 0x20 bias |
| 03, 04, 0B, 0C | Erase line, to end of line, to end of screen, clear and home |
| 05 20, 05 21 | Hide or show the cursor. Both preserve its glyph and blink interval. |
| 05 22 ch | Select a text cursor glyph in the active font. The byte is a direct glyph index. Missing glyphs in older fonts use an underline. |
| 1B 60 i r g b a, 1B 61 i r g b a | Set foreground or background text color i (0–15) independently. The display is opaque. |
| 06, 08, 09, 0A, 0D | Right, left, up, down, carriage return |
| 1B 20 00 x y w h fg bg | Define a bordered rectangle in the native grid |
| 1B 20 type 00 00 w 18 fg bg border | Full screen for type 01 with width 28 hex or type 02 with width 50 hex |
| 1B 21, 1B 24 | Select or end the display on the target device. |
| 1B 22 save x y w h fg bg, 1B 23 | Push or pop a text or graphics overlay. Save 01 clears and restores the region. Save 00 writes through. |
| 1B 25 x y w h | Set a text working area relative to the current overlay or pane. |
| 1B 2C g b X Y W H, 1B 2D g b X Y | Capture or restore a rectangle. Capitals denote unsigned big-endian words. Text uses cells including attributes. Graphics uses indexed pixels. |
| 1B 2E g b, 1B 2F n | Select a captured pixel tile or logic operation (00 store, 01 AND, 02 OR, 03 XOR). |
| 1B 35 n, 1B 36 n | Switch scaling or overlap protection off (00) or on (01). |
| 1B 3C n, 1B 3D n, 1B 3F n | Transparent graphics text, bold or proportional graphics text. |
| 1B 30, 1B 31 slot color | Reset palette or set a six-bit RGB palette value |
| 1B 32 n, 1B 33 n, 1B 34 n | Foreground, background or active border slot |
| 05 23 n | Q9 extension. Set the current window’s cursor interval in 10 ms units per change. Zero keeps the cursor steady. Keyboard input restarts the visible phase. Use `display 05 23 19` for 250 ms or `display 05 23 32` for the 500 ms default. |
| 1F 20/21, 1F 22/23, 1F 24/25 | Reverse, underline or blink on/off |
| 1B 6F text | Set a 12-byte ASCII pane title padded with NULs. |
| 1B 70 n | Q9 extension. Values 0–6 select grid, horizontal, vertical, development, 128, 80 or 40 columns. Value 7 selects the mosaic and 8 selects the cascade. |

### Level 2 drawing

The [CoWin command table](https://github.com/nitros9project/nitros9/blob/96f1dd32c26921731921c0941e252a1353636237/level2/coco3/modules/cowin.asm#L92-L198)
defines the parameter lengths. Each drawing command starts with 1B.
Coordinates and radii use high byte first. Relative coordinates are signed.
Even codes 40 through 4A use absolute coordinates. Add one for relative
coordinates. Only SetDP and LineM move the drawing position.

| Code | Operation |
| --- | --- |
| 40, 42, 44, 46, 48, 4A | SetDP, Point, Line, LineM, Box, Bar. Each takes X and Y. |
| 4E, 4F | Position the pointer at X,Y or flood fill from the drawing position. |
| 50, 53 | Circle or filled circle with one radius. |
| 51, 54 | Ellipse or filled ellipse with X and Y radii. |
| 52 | Arc with two radii and two direction vectors. |

Q9 uses its own indexed 320×200 renderer. Types 05 and 07 share pairs of
logical horizontal pixels. Type 08 is the closest fit for 16-color drawing.
Full-screen graphics text uses the built-in bitmap or a selected Level 2
font. Native Q9 graphics commands still use explicit presentation.
Overlays nest up to eight levels and use group FF for saved cells.
Blocks must fit the destination and use the same representation. Q9 does
not reproduce GIME memory layouts, all packed GPLoad formats or text block
wrapping. Graphics overlays use character coordinates. Saved regions cost
one byte per indexed pixel. Nested coordinates are relative to the parent.

## Console font buffers

Run one of these procedures in a window to change its font. The procedure
loads all three native sizes and selects the family for the current window.
Other windows keep their selection. The default at boot is Source Code Pro.

| Command | Typeface | Group (hex) |
|---|---|---|
| `fconsole` | Source Code Pro Medium | C8 |
| `fjet` | JetBrains Mono Regular | C9 |
| `fplex` | IBM Plex Mono SemiBold | CA |
| `fvt323` | VT323 | CB |

The bundled `.fnt` files contain only three GPLoad records. Loading a family
keeps the window’s current font selection. The shortcuts above run `merge`
and then a separate `display` command. For example, from a serial shell:

```sh
merge /dd/SYS/FONTS/jet.fnt >/w2
display 1b 3a c9 00 >/w2
```

The first command loads the shared buffers. The second selects JetBrains
Mono on the second window. Another window can select the same family with
`display 1b 3a c9 00 >/w3` without reading the SD card again.
Use `display 1b 3a 00 00` to return to the default family.

The Pi startup script streams `/dd/SYS/FONTS/console.fnt` to WINMAN with
`merge`, which concatenates files using binary I$Read and I$Write. Each
font file is an executable display stream. Send only trusted files to a
window. Use one writer per window until a transfer finishes. A short
transfer leaves the parser waiting for the rest of the declared bytes.

Try these commands from the console or serial shell. The first pair selects
a specific font, then restores automatic selection. The last pair removes
the shared group to show the boot font, then loads it again.

```sh
display 1b 3a c8 01 >/term
display 1b 3a 00 00 >/term
display 1b 2a c8 00 >/term
merge /dd/SYS/FONTS/console.fnt >/term
```

| Hex bytes | Action |
|---|---|
| 1B 29 g b len | DefBuf reserves space for a new buffer. |
| 1B 2B g b fmt width height len data | GPLoad creates or replaces a font, cursor or image. |
| 1B 6D g b len32 | DfnGPBufX reserves a buffer with a 32-bit length. |
| 1B 6E g b fmt width height len32 data | GPLoadX accepts a 32-bit payload length. |
| 1B 3A g b | Font selects a shared buffer for this window and repaints its text. |
| 1B 2A g b | KilBuf frees one buffer, or the group when b is zero. |

These commands use the [Level 2 window protocol](https://www.lcurtisboyle.com/nitros9/EOUDOCS/NitrOS-9_EOU_Level_2_Windowing_System_Manual.pdf).
Width, height and ordinary lengths are 16-bit big-endian values. The
extended lengths are 32-bit big-endian. Other parameters are single bytes.
Application groups are 1–199, system groups 200–254 and buffer numbers
1–255, all in decimal. WINMAN allocates each descriptor and payload from
the system arena. Replacements keep the old allocation until the entire
new payload arrives. Invalid or oversized transfers
are consumed without changing the previous font. Explicit selections keep
their group and buffer number across deletion and reloading.

- Format 08 stores two palette indices per byte, high nibble first.
  Pad an odd-width row in the low nibble. A 32×32 icon uses 512 bytes.
  PutBlk decodes the pixels at the destination with the active logic mode.
- Format 88 stores a row-major byte per indexed pixel.
- Format 05 supports Level 2 6×8 and 8×8 bitmaps of 128 or 256 characters.
  Each row starts at the most significant bit.
- Q9 format 85 stores 256 glyphs in byte order, optionally followed by the
  Unicode characters listed in `winman/unicode.h`, top row first,
  four pixels per byte starting at the low two bits, padding the last byte
  in rows that are not a multiple of four pixels. Coverage runs from zero
  (background) to three (foreground). The legacy 95-glyph layout
  starting at ASCII 32 is recognized by length. Each current family uses
  267,810 bytes of GP data, and `console` another 142,200 for 4K. Codes
  32–126 retain the native typeface.
  Other slots come from the NitrOS-9 WildBits banner font. The console
  interprets bytes below 32 as controls during text output. `05 22 ch`
  accepts every index including 00 and FF. Run
  `python3 make_console_font.py --refresh-extended` in the font directory
  with NITROS9_ROOT set to refresh the WildBits glyphs from the pinned tree.
- Q9 slot 00 follows the grid within a family. Group 00 defaults to C8.
  In each family, buffers 01, 02 and 03
  hold 8×16, 12×32 and 24×32 respectively. Buffers 04 and 05 hold
  15×22 and 24×45 glyphs for 1080p. Missing fonts fall back to the built-in
  monochrome face. Selecting a different size explicitly scales it to the
  window cells. Graphics text and AGI are independent.

## USB mouse and Get/Put buffers

Run `gplist` from either shell. It queries the shared pool through
`/term` and prints the group and buffer in hex, type, pixel dimensions,
allocated capacity, total payload bytes and buffer count. Use `mfree` for system memory. Reserved and incomplete
buffers consume space too. Reloading an existing key can temporarily show
both its current entry and the pending replacement.

Plug in a USB HID boot mouse. The pointer appears when the mouse is
detected. Left-click to focus the top visible pane under the pointer.
In `wstack` or the Alt-S cascade, drag a title to move the window by pixels.
The title stays under the original grab point. Text keeps its character grid
inside the window. Double-click the title to maximize or restore. Drag any
corner or edge to resize by pixels. Use the top four pixels for the top edge.
The opposite edge or corner stays put, and graphics scale with the moving
edge. The text viewport reports the number of complete cells. Text outside the visible area is
clipped and becomes visible again when the window grows. The text cursor
stays within the visible area. The minimum outer size is 4×3 cells, or
larger if needed to fit a defined working area. Close nested overlays
before resizing. A resize cannot enter a protected window.
Fixed layouts retain their geometry. Run `window mouse` on a window or
`window /w1 mouse` from serial to read grid-relative pixel coordinates,
button bits (left 1, right 2, middle 4), cumulative wheel motion and the
window containing the hotspot. Three-byte boot reports have no wheel.

Alt-Tab and Shift-Alt-Tab display the switcher and cycle through windows.
A filled title bar and thin outline identify each bordered pane. The active
pane uses its configured accent color. An explicit title takes priority over
the foreground program name. In custom layouts, title buttons appear at
14 columns. Use the `volume` command to adjust the master sound level.

- Click `_` to minimize, then click its numbered task at the bottom to
  restore. At least one window stays visible.
- Click `X` to send S_QUIT to the newest process that inherited this
  terminal as standard input. Programs can intercept it. The window
  closes when its last path and explicit attachment are released.
  The primary console has no close button. Output redirection alone does
  not give the terminal control over a process.

Startup loads CC 01 for the arrow, CC 02 and 05 for diagonals, CC 03
for horizontal resizing and CC 04 for vertical resizing. WINMAN centers
the resize image on the pointer. A hidden cursor stays hidden. Each
window initially uses CC 01. GCSet changes the selection for one window. Group zero hides
the pointer over that window. A missing or non-cursor key leaves the
selection unchanged. For example, try these commands from serial.

```sh
gplist
display 1b 39 00 00 >/w2
merge /dd/SYS/CURSORS/arrow.cur >/w2
display 1b 39 cc 01 >/w2
```

The arrow file contains one GPLoad record and no selection command.
Q9 format 86 accepts widths divisible by four through 32 pixels and
heights from 1 to 32. The upper-left pixel is the hotspot. Rows run
top to bottom, four pixels per byte, low pair first. Values 0, 1, 2
and 3 mean transparent, black, white and invert. WINMAN owns the GP
buffers and hit testing. VIDPI copies the selected image and restores
the pixels beneath it when the pointer moves.

## Graphics windows

Run `wgfx` from `/term`. It writes to all four panes and returns immediately.
Use Alt-F2 or Alt-F3, then Alt-Enter to enlarge a picture. Alt-Enter again
restores the grid. Return to the shell with Alt-F1 and run `wreset` to
clear the demo. The demo opens no new shells.

To draw a yellow circle with a blue interior on the second pane, run

```sh
window /w1 grid
window /w2 g1
display 1b 78 00 a0 64 32 0e 1b 7c 00 a0 64 01 1b 7a <>/w2
```

Use `window /w2 text` to reveal its text buffer. Any window can switch
modes independently. Entering G1 or G2 starts a fresh 320×200 canvas with
16 or 256 palette entries. Mode 03 uses a 640×240 canvas with 256 entries.
WINMAN allocates the larger buffers on entry and releases them on exit.
Query `Q9A_SS_CANVAS_SIZE` for the active width in the low 16 bits and
height in the high 16 bits. The renderer scales the canvas into a centered 4:3 viewport
using nearest-neighbor sampling. Moving, covering and maximizing a window
preserve its pixels. Text output continues to update the underlying text
buffer. `window size` always reports text cells.

Use raw I$Write for binary data. Each Q9 graphics extension begins with
hex 1B. All arguments are unsigned bytes except x, x2 and width, which
are 16-bit big-endian. The origin is at the top left. A color is a palette
index. G1 uses the low four bits. The initial 16 entries come from the
text palette. Higher entries use RGB332.

| Hex bytes | Operation |
|---|---|
| 1B 66 | Clear pending console-font labels |
| 1B 67 x y character color | Add a console-font ASCII glyph with an 8×12 canvas footprint |
| 1B 71 mode | 00 text, 01 G1, 02 G2, 03 640×240 indexed |
| 1B 72 index red green blue | Set one graphics palette entry with 8-bit channels |
| 1B 73 color | Clear canvas |
| 1B 74 x y color | Point |
| 1B 75 x y x2 y2 color | Line |
| 1B 76 x y x2 y2 color | Outline rectangle |
| 1B 77 x y x2 y2 color | Filled rectangle |
| 1B 78 x y radius color | Circle outline |
| 1B 79 x y width height data | Upload a row-major block of width × height indices |
| 1B 7A | Present pending graphics, palette and label changes |
| 1B 7B x y character color | Draw a transparent 8×8 ASCII glyph |
| 1B 7C x y color | Four-connected flood fill |
| 1B 7D x y width height x2 y2 | Copy pending pixels to x2,y2 within this pane |
| 1B 7E x y width height key data | Draw a row-major sprite, skipping indices equal to key |

Console-font labels are an overlay on the full canvas. WINMAN samples their
glyphs at framebuffer resolution and keeps up to 512 glyphs per pane. The
label layer is separate from indexed-pixel copies and clears. Programs can
query `Q9A_SS_CANVAS_TEXT` before using the label commands on older systems.

Copy and sprite dimensions follow the block limits below. Copies read the
back buffer, including changes made since the last Present. Overlapping
regions behave as if the source were saved first. The copy clips at both
source and destination edges. A sprite leaves the background intact where
its pixels match the key. G1 compares the low four bits of both values.
G2 and mode 03 compare all eight. A fully transparent sprite causes no redraw.

For example, in graphics mode this draws a 3×2 sprite with transparent
index 0 at (10,10), copies it to (20,10) and presents both changes.

```text
display 1b 7e 00 0a 0a 00 03 02 00 00 0e 00 0e 0e 0e <>/w1
display 1b 7d 00 0a 0a 00 03 02 00 14 0a 1b 7a <>/w1
```

Line and rectangle endpoints must be inside the canvas and are inclusive.
Block width and height range from one pixel to the active canvas dimensions. The receiver consumes the
entire valid block even when its right or bottom edge is clipped. Payload
bytes are literal, including CR, NUL and Escape. Use a single writer per
pane during a transfer. Alt-T resets the parser if a writer stops midway.

G1 and G2 use two 64,000-byte buffers with one byte per pixel. Present copies the changed bounding rectangle to the displayed buffer.
The compositor clips to visible spans, so even a focus change cannot expose
unfinished drawing. Presentation is synchronous without vertical sync.
The focused window receives keyboard input. Raw arrow sequences are ESC [
followed by A/B/C/D. In graphics mode F1–F12 send ESC [ followed by
11, 12, 13, 14, 15, 17, 18, 19, 20, 21, 23 or 24 and a tilde.

## Benchmarking

Run `gfxbench` with `/w1` in 80×24 mode to measure text, scrolling, fills,
frame uploads, rectangle copies and transparent sprites. Run `wstack` followed by `gfxbench stack` for window
switching. See [memory profiles and test conditions](CACHES.md).

## Verification

From `kernel/ports/arm64` with the Pi build dependencies on PATH and
`Q9_TOOLS_ROOT` and `Q9_TINYUSB_ROOT` configured, run:

```sh
Q9A_BOARD=pi400 Q9A_BOOT_SOURCE=sd sh build.sh build/pi400-graphics
python3 tests/descriptor_test.py
python3 ../../../driver/video/winman/tests/windows_test.py build/pi400-graphics
python3 tests/io/bindings_test.py build/pi400-graphics
python3 tests/boot/boot_test.py build/pi400-graphics/q9boot
python3 tests/install/install_test.py build/pi400-graphics
```

The host test exercises HID reports, the window manager and a simulated
framebuffer. It runs the demo files through the command parsers with mock
I/O. The ARM64 test runs packaged modules with simulated hardware in QEMU.
Use the procedures above to check actual HDMI, keyboard and Q9 shell behavior.

For a live test, start with the USB serial prompt idle and no extra
shells or jobs holding the secondary windows. Close other serial clients.
This replaces HDMI contents, starts 23 ten-second jobs, checks that
a twenty-fourth wildcard open returns 221, runs the procedures, checks buffer
usage and leaves the primary display at 80×24. Watch HDMI during the
pauses to compare each scene with the table above.

```sh
python3 tests/usb/window_hardware.py /dev/cu.usbmodemQ9PI4001 --rounds 2 --pause 2
```
