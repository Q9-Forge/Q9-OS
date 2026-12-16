# `q9wdrv` — Preliminary C Graphics Driver for `q9wm`

> **Status: Early Preliminary C Prototype (Discussion Draft)**
>
> This directory contains an initial, portable C port (`q9wdrv.c` / `q9wdrv.h`) of the Q9-Forge 68k assembly framebuffer driver (`legacy_68k_asm/gdp.a`). It compiles cleanly into a standalone 68k driver module via QCC and passes host unit tests for all 7 video modes and drawing primitives, **but it has not yet been tested on target hardware or in the full `q9wm` runtime stack**.
>
> Please treat this code and document as a **basis for architectural discussion** before integrating it into `main` or building the compositor on top of it.

---

## 1. The Three Components: Manager (`q9wm`), Driver (`q9wdrv`), and Keyboard Reader (`q9kbd`)

Following the classic OS-9 / Q9-OS I/O architecture, graphics and windowing are split cleanly into **three cooperating modules** below IOMan:

```text
  Application (shell, tools, graphics programs)         q9kbd (background helper)
        │  Q$Open / Q$ReadLn / Q$Write / Get/SetStt           │  QSS_KbdPath + QSS_KeyIn
        ▼                                                     ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │  IOMan                                                              │
  └─────────────────────────────────────────────────────────────────────┘
        │
        ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │  q9wm  (Window File Manager — hardware-independent)                 │
  │  • Path parsing: /<dev> (console), /<dev>/<bitmap> (window),        │
  │    /<dev> opened as directory (lists active bitmaps)                │
  │  • Per-bitmap terminal state (owner, busy flag, input buffer,       │
  │    special chars, page pause, tab expansion, Q$ReadLn line editor)  │
  │  • Keyboard routing & focus management (with q9kbd)                 │
  │  • Dispatches drawing & window GetStat/SetStat calls to the driver  │
  └─────────────────────────────────────────────────────────────────────┘
        │  Driver entry table (Init / Read / Write / GetStat / SetStat / Term)
        ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │  q9wdrv  (Graphics / Framebuffer Driver — display-side)              │
  │  • Owns framebuffer / VRAM access and video-mode pixel packing      │
  │  • Maintains plotter state (DrawX/Y, colors, logic op, clip rect)   │
  │  • Executes drawing primitives (Point, Line, Rect, Fill, Circle…)   │
  │  • Future: bitmap allocation, window stacking, dirty-rect           │
  │    compositing, CLUT/palette, and hardware display backends         │
  └─────────────────────────────────────────────────────────────────────┘
        │
        ▼
  Display Backend (MMIO VRAM + CRTC on 68k, i82786 in Q9-Flux,
                   or software framebuffer on ARM64 / ARM32 / x86 / RV64)
```

### What the File Manager (`q9wm`) Does
`q9wm` (see [`../README.md`](../README.md) and [`../docs/spec.md`](../docs/spec.md)) is an **SCF-like file manager** extended with named bitmaps (windows):
- Every bitmap behaves like its own terminal path (`/<dev>/<bitmap>`), with its own owner, input queue, line editor, and pseudo-FD metadata so standard tools like `dir /g` work naturally.
- `q9wm` **never touches pixels or display hardware**. All rendering, bitmap memory management, and compositing belong to the driver underneath.
- For compatibility with existing OS-9/68k graphics software (OS-9 Windows / Q9 window/graphics protocol), `q9wm` preserves the status code numbers, error codes, and bitmap descriptor layout.

### What the Device Driver (`q9wdrv`) Does
`q9wdrv` is the **device driver** that implements the actual graphics operations:
- **Core engine (`q9wdrv.c` / `q9wdrv.h`):** Pure, target-agnostic ANSI C with zero external library dependencies. All pixel packing, clipping, logic operations, and geometric primitives operate on a `struct q9wdrv_fb` (VRAM pointer, stride, height, mode) and a `struct q9wdrv_plotter` state struct.
- **68k OS-9 glue (`q9wdrv_68k_entry.a` + `q9wdrv_entry()`):** Thin assembly module header and entry branch table (`Init`, `Read`, `Write`, `GetStat`, `SetStat`, `Term`) that forwards register arguments into `q9wdrv_entry()`. On 68k, geometry and mode are read from the Q9 CRTC register pair (`0xFFFFA000`) and VRAM base from `V_PORT` in device static storage.
- **Reference assembly (`legacy_68k_asm/gdp.a`):** Kept in `legacy_68k_asm/` as the original 68k assembly reference from which `q9wdrv.c` was ported.

### What the Keyboard Reader (`q9kbd`) Does
`q9kbd` (see [`../q9kbd/q9kbd.c`](../q9kbd/q9kbd.c)) is a tiny **background helper process** (e.g. `q9kbd /g /term &`) that feeds keyboard input into `q9wm`:
- In the classic 68k OS-9 window manager, the file manager internally forged a kernel process descriptor (`F$AllPrc`/`F$AProc`) to poll the keyboard — which relied on internal 68k kernel offsets and is not portable across CPUs.
- Instead, `q9kbd` opens the graphics console (`/<dev>`) and the keyboard device in user state, clears the keyboard's path options and hands the path to `q9wm` (`QSS_KbdPath`) with an optional focus-switch key and focus mode. `q9wm` keeps the path (via `Q$Dup`) for console output; it never opens a device itself, because a nested `Q$Open` inside a manager call overruns the caller's system stack.
- `q9kbd` then waits for keys (`SS_Ready`, else `SS_SSig` and sleep, so it never blocks the device with a pending read) and passes each one with `QSS_KeyIn`; `q9wm` handles focus switching and routes characters (as well as interrupt/quit signals such as `Ctrl-C`) to the input buffer of the currently focused window — using public syscalls only and working identically on 68k, x86, ARM64, and ESP32.

---

## 2. How the Plotter Protocol Works

`q9wdrv` follows the **Q9 graphics plotter model** (compatible with the OS-9 Windows `SS_*` status codes):

- `SS_Move` (`0x141`) / `SS_MvRel` (`0x155`) set or shift the current plotter cursor `(draw_x, draw_y)`.
- `SS_Color` (`0x148`) sets foreground and background color.
- `SS_Log_Op` (`0x14A`) configures the logic operation (`Replace`, `AND=2`, `XOR=6`, `OR=7`) and optional bitmask.
- `SS_Clip` (`0x14D`) sets (or disables when `D4 == 0`) an active clipping rectangle.
- `SS_Point` (`0x142`), `SS_Line` (`0x143`), `SS_Line_OE` (`0x159`), `SS_Rect` (`0x144`), and `SS_Fill` (`0x14C`) draw **relative** to `(draw_x, draw_y)` and update the cursor to the endpoint.
- `SS_Circle` (`0x145`) draws a midpoint circle of radius `r` around `(draw_x, draw_y)` **without** moving the cursor.
- `SS_FBGetPx` (`0x1000`, Q9 GetStat extension) reads a single pixel at absolute `(x, y)` and returns `E$Param` (`0x00E1`) if out of bounds.

Supported pixel formats (all 7 Q9 video modes):
`INDEXED1` (0), `INDEXED2` (1), `INDEXED4` (2), `INDEXED8` (3), `RGB565` (4), `RGB555I` (5), `RGB888` (6).

---

## 3. Building and Testing

### Host Unit Tests (macOS / Linux)
Tests all 7 video modes, pixel round-trips, `Line`, `Line_OE`, `Rect`, `Fill`, `Circle`, clipping, logic ops, and out-of-bounds error handling:

```sh
cc -Wall -Wextra -Werror -O2 -DQ9WDRV_HOST_TEST q9wdrv.c test_q9wdrv.c -o /tmp/test_q9wdrv
/tmp/test_q9wdrv
```

### 68k Module Build (QCC Toolchain)
Builds the standalone 68k OS-9 driver module (`build/q9wdrv`, ~10.5 KiB, zero external C-library dependencies):

```sh
Q9SDK=/path/to/Q9SDK sh build.sh
```

---

## 4. What Is Still Missing / Needs Testing

Because this is a **preliminary prototype**, the following items are intentionally not finished yet:
1. **Target & emulator testing:** `q9wdrv` has not yet been loaded and exercised inside `Q9-Flux-68k` or connected to `q9wm` on a running target.
2. **Bitmap & window management:** `SS_CrBm`, `SS_RmBm`, `SS_OWnd`, `SS_CWnd`, `SS_TWnd`, `SS_BWnd`, `SS_MWnd`, etc. (currently `q9wdrv` draws directly onto a single framebuffer; `q9wm`'s RAM test driver `tests/q9wmtd` handles the bitmap table separately).
3. **Compositor & display backends:** Combining per-bitmap offscreen buffers with window stacking and dirty-rectangle updates onto a framebuffer (or hardware display processor like the i82786).
4. **Palette, text, and blits:** `SS_clut` / `SS_clutall`, font/string rendering (`SS_String`), arcs, and block transfers (`SS_Blt_EO` / `SS_Blt_ET`).

---

## 5. Open Questions for Discussion (with Boisy)

1. **Relationship to `driver/video/winman/`:** How should `q9wm` + `q9wdrv` (OS-9/68k OS-9 Windows-compatible file manager + driver) and `driver/video/winman/` (cross-platform CoCo/Level-2-style WinMan on Pi 400 / Pi Zero / x86) relate going forward? Should they share a common low-level display/framebuffer backend (`driver/video/bcm/`, `driver/video/common/`) or a common compositor layer?
2. **Driver ABI boundary:** On 68k, `q9wm` currently mirrors the legacy 68k static-storage offsets so existing 68k graphics drivers still work. For cross-platform C targets (ARM64, ARM32, x86, RV64), what clean C interface should connect `q9wm` and `q9wdrv`?
3. **Next milestone:** Should we first validate `q9wdrv` standalone on `Q9-Flux-68k`, or merge `q9wmtd`'s bitmap table into `q9wdrv` so `q9wm` + `q9wdrv` can be tested end-to-end as a pair?
