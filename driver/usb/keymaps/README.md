# Keyboard layouts

[German version](README_de.md)

The USB keyboard drivers translate with the built-in US layout. `setkey de`
loads another layout for the letter, digit and punctuation keys from
`/dd/SYS/KEYMAPS`. All other keys (Enter, Escape, cursor, function and
keypad keys) keep the built-in translation.

## Path of a layout

1. Each text file here describes one layout. `tools/image/common/keymaps.py`
   encodes it as a `struct q9_keymap` record ([q9keymap.h](../../../include/q9keymap.h)).
   The shared graphical distribution installs the records in `/dd/SYS/KEYMAPS`.
2. `setkey` sends the record to `/term` with `Q$SetStt` code `Q9A_SS_KEYMAP`.
   The kernel checks the buffer like other codes from `0x7300` to `0x73FF`.
3. The native SCF manager passes codes it does not handle to the driver's
   optional `set_status`. `scpicns` forwards the record to the keyboard of
   the primary console with `Q9D_KEYMAP_SET`.
4. `usbhost` (Pi 400) and `usbpc` (native x86-64) validate the record and keep
   a copy. `hid.c` then translates with it.

`setkey us` sends the bare name `us` and restores the built-in layout.

## File format

```text
name de
altgr yes
# usage plain shift altgr [caps]
28 z Z -- caps
20 q Q @  caps
```

- `usage` is the decimal HID keyboard usage. HID names keys after the US
  layout, so usage 28 is the key labelled Z on a German keyboard.
- A character field is one printable ASCII or Latin-1 character, `€`, `0xNN`
  for another byte, or `--` for no character.
- `caps` lets Caps Lock act like Shift for this key.
- `altgr yes` makes the right Alt key select the AltGr layer. The left Alt key
  keeps the window shortcuts and the escape prefix.
- Assignable usages are 4 to 39, 45 to 56 and 100 (the extra ISO key).

The record holds one byte per character: ASCII, Latin-1 from `0xA0`, and
`0x80` for the euro sign. The keyboard driver sends everything outside ASCII
as UTF-8, for example `C3 A4` for `ä`. The SCF line editor and `q9sh` treat
these bytes as one character.

## Limits

The layout applies to USB keyboards behind `scpicns`/`scpc` on the native
64-bit systems. The Pi Zero and the 32-bit PC console do not accept layouts
yet. Run `python3 driver/usb/tests/usb_host_test.py` for the translation and
`kernel/ports/x86_64/test_keymap.py` for a QEMU check of the whole path.
