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

## Interactive ReadLn

The native and parameter-block ports use the same editor. Plain ReadLn
retains its usual buffer and count. For interactive editing, pass a
zero-initialized [q9_line](../../include/q9readln.h) to `q9_readedit`.
This uses ReadLn edition 2 and installs the prompt signal handler for the
duration of the call. Raw Read stays byte-oriented.

SCF retains the device while waiting for input, including split escape
sequences. Native SCF records the owning path and IOMan associates a
pending path operation with its caller. On parameter-block ports SCF
selects the device input queue on open. Output can continue during a read.
Each reader releases ownership on return, cancellation or exit.

At the shell prompt Ctrl-P and Ctrl-N recall commands, and Tab requests completion.
The caller supplies recent history in a 3,300-byte snapshot. SCF handles
recall, draft restoration, insertion, deletion and cursor motion. Tab
returns the current text and cursor with `complete` set. The caller can
resolve names, update the text, length and cursor, then resume with a new
ReadLn. This releases the queue during completion. Two shells sharing a
terminal can still interleave prompts or take turns at that boundary.
A normal completed record includes its final CR. Keyboard signals follow
the path options, so the default Ctrl-E sends quit. Use End to move to
the end of a line.

Run `sh manager/tests/run_shared_io_tests.sh` for host tests and
`python3 kernel/ports/arm64/tests/sysgo_test.py` for competing shells.
