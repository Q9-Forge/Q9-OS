# scf – terminal file manager

German version: [README_de.md](README_de.md)

`scf` handles character devices (terminals): line editing for `Q$ReadLn` (backspace, delete
line, echo, pause, upper case), `Q$WritLn` with line feed, the option table (`SS_Opt`), signals
for interrupt and quit keys and one active line reader per device. Interface: [docs/abi.md](docs/abi.md).

| File | Content |
|---|---|
| [scf_common/console.json](scf_common/console.json) | shared descriptor defaults |
| [scf_common/terminal.h](scf_common/terminal.h) | path initialization, SetStat validation, keyboard signals and mapping |
| [scf_common/line.h](scf_common/line.h) | interactive ReadLn editor shared by both request ABIs |
| `scf_common/stream.h` | shared editing, case mapping, echo and record output |
| `scf_common/native.c` | native request binding for ARM64, RV64 and x86-64 |
| `scf_common/q9scf.c` | parameter-block binding for ARM32, x86 and ESP32 |
| `tools/image/x86/build_manager.sh` and `scf_esp32/` | port entry tables and kernel-call adapters |
| `scf_68k/q9scf.c` | the 68k file manager in C |
| `scf_68k/q9scf_68k_entry.a` | module header, entry table, driver and kernel adapters |
| `build.sh` | build with the QCC chain (module `build/scf`, owner 0.0) |

Test: `manager/tests/run_io_chain_test.sh`.

## ReadLn editing

Ordinary ReadLn interprets the 32 input mappings of the open path.
The shared [console defaults](scf_common/console.json) enable insertion.
Use `tmode noinsm` for overwrite and `tmode insm` to restore insertion.
A mode toggle affects the current path, including duplicated references.
Raw Read bypasses the editing table. The configured interrupt and quit
characters still take precedence.

| Keys | Ordinary ReadLn |
|---|---|
| Ctrl-B, Ctrl-F | Move one character left or right |
| Ctrl-Z, Ctrl-A | Move to the start or end |
| Ctrl-H, DEL | Delete the previous character |
| Ctrl-L, Ctrl-R | Delete a word to the left or right |
| Ctrl-K | Delete the rest of the line |
| Ctrl-U, Ctrl-X | Clear the line |
| Ctrl-P | Reprint through the cursor |
| Tab | Toggle insert and overwrite |
| Ctrl-D on an empty line | End of file |
| CR, LF | End of record |

To delete under the cursor, assign a key with `tmode delchru=DEL`.
Restore the default with `tmode delchrl=DEL`. Signal keys, reserved edit
codes and custom string mappings are separate from the built-in actions.

## Tabs in WriteLn

WriteLn replaces the tab character of the path (`pd_tabch`) by spaces up to
the next tab stop (`pd_tabsiz`). The console defaults are tab and 8 columns.
A tab character of zero turns this off, as on the SSH terminals `tty0` and
`tty1`, where the remote terminal places tabs. Raw Write never changes a tab:
in a window that byte is the Level 2 code for cursor up.

## Interactive ReadLn

Both ABIs use ordinary ReadLn with a byte buffer and count. Raw Read
stays byte-oriented. The shell uses the optional Q9 SCF SetStat
`Q9A_SS_PRELOAD` before ReadLn with a 255-byte buffer. SCF copies the
printable draft, cursor and control-key mask from
[`q9_scf_preset`](../../include/q9io_abi.h). A zero mask cancels the preset.

A completed record includes its final CR. A selected Tab, Ctrl-P or Ctrl-N
returns a short record with that key inserted at the cursor instead.
The shell resolves completion and history locally and presets the revised
draft. ANSI navigation works across split input packets. The path options
still control keyboard signals.

SCF keeps the input queue across these short records. Other readers wait
while output continues. Completion of the line, cancellation, close or exit
releases ownership. Native IOMan tracks the caller on the system path.
Parameter-block IOMan uses the device input lock.

The USB and PC keyboard drivers translate navigation and keypad keys
through `include/q9keys.h`. The shell accepts CSI and SS3 navigation
sequences on local and remote paths. For example, `tmode home=moveend`
rebinds Home and `tmode home=default` restores it. Byte 127 is separate
from the forward Delete sequence (CSI 3 ~).

The eight shell bindings occupy the four padding bytes before `pd_inmap`
in the 560-byte path options record. Each nibble contains the action plus
one, or zero for the default. The low nibble holds the even-numbered key.
The key order and defaults are defined in `include/q9scf_fields.h`.

Run `sh manager/tests/run_shared_io_tests.sh` for host tests and
`python3 kernel/ports/arm64/tests/sysgo_test.py` for competing shells.
