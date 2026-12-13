# Shared SCF

The console descriptors on ARM64, RV64, x86 and ESP32 use
[console.json](console.json). The descriptor builder embeds the path and
unit records in each module. No JSON parser or external configuration file
is needed at boot. Custom native descriptors can still supply their own map.

[terminal.h](terminal.h) initializes each open path, validates option changes,
recognizes keyboard signals and maps editing keys. [stream.h](stream.h)
handles byte and record transfers, echo, editing and output formatting.
The adapters handle device dispatch, storage and waiting.

| Binding | Requests |
|---|---|
| native.c | ARM64 and RV64 retain partial lines across scheduler calls and return keyboard events to the kernel. |
| q9scf.c | x86 and ESP32 wait inside the request and use Q$Send to signal the reader. |

## Path options

Each new open takes its defaults from the descriptor. Duplicate and
inherited paths refer to the same options. A SetStat changes that open
only. SCF checks a candidate before replacing any settings. The end of
record is read-only and the current column and error state are maintained
by SCF. The supported subset excludes flow control and mapped strings.

Q9-Tools exposes the same 560-byte SCF options on all four targets.
The parameter-block binding also accepts the previous 32-byte SS.Opt
record. Its interrupt and quit fields are at offsets 16 and 17.

By default Ctrl-C sends interrupt (3) and Ctrl-E sends quit (2) to the
process reading the path. These are input events. A program doing
computation without reading will see the key on its next read. The
interactive shell intercepts signals while waiting for a command.

Read and Write bypass record editing and formatting. For binary input,
save the options, set pd_intr and pd_quit to zero with SetStat, use Read,
and restore the saved options on every return path. ReadLn and WritLn
remain record operations. Ctrl-D at the start of a line returns EOF.
Ctrl-U and Ctrl-X erase a line. BS and DEL erase one character.
