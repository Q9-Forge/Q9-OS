# q9wm – window file manager

[German version](README_de.md)

`q9wm` serves the graphics device: every bitmap (screen window) is a path of its own. It is in
the planning stage; there is no code yet.

## Paths

| Path | Meaning |
| --- | --- |
| `/<dev>` | console path: input from the keyboard, output to the attached terminal |
| `/<dev>/<bitmap>` | one bitmap; character input and output through the graphics driver |
| `/<dev>` opened as directory | one directory entry per bitmap |

Each bitmap behaves like a terminal of its own: owner, busy flag, page line counter, special
characters and an input buffer. Line editing for `Q$ReadLn`, tab expansion and the end of page
pause work as in [scf](../scf/README.md).

## Division of work

```
q9wm (manager, C)        paths, bitmap names, character I/O, keyboard and focus
   |  status codes + small driver interface
graphics driver (C + asm) bitmaps, window list, stacking order, mouse and cursor
   |  back end
   +- display processor with hardware windows (the emulator models it in software)
   +- plain frame buffer: composition in software with dirty rectangles
```

The manager stays independent of the hardware. Composition (stacking order, clipping, building
the hardware window lists or copying into the frame buffer) belongs to the graphics driver.

## Compatibility

Status codes, their parameters, error numbers and the bitmap descriptor stay binary compatible
with the existing graphics interface, so present programs keep working. At first q9wm also uses
the present static storage layout of the graphics driver. All accesses to it sit in one C
module; when the compositor arrives, only that module changes to a new driver interface.

## Specification

Behaviour, data layouts and interfaces: [docs/spec.md](docs/spec.md).

## Plan

1. q9wm for 68k in C (C body and assembler entry file, as in `scf_68k`), the keyboard reader
   `q9kbd` and a small test driver: bitmaps in RAM, no composition. Check paths, create bitmap, read/write, directory and
   keyboard in the emulator.
2. Move the line editing shared with scf into common code.
3. Compositor in the graphics driver.
