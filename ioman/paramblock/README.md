# Parameter-block IOMan

x86 and ESP32 build the same C files in this directory. They share
[path helpers](../core/paths.h) with the native implementation. The caller's
privilege comes from the logical frame interface in `q9_port_frame.h`.

The [x86 build](../../tools/image/x86/build_ioman.sh) links the
[x86 entry](../../kernel/ports/x86/ioman_entry.S). The
[ESP32 build](../../kernel/ports/esp32/modules.py) uses an
[Xtensa entry](../../kernel/ports/esp32/ioman_entry.S) and
[call adapters](../../kernel/ports/esp32/ioman_calls.c).

## Path inspection

`Q$GetPD` edition 1 returns a descriptor pointer to system callers only.
Edition 2 copies a [path report](../../include/q9path_info.h) to a checked
caller buffer. Callers can enumerate system paths, resolve a local path or
read the next owner of a system path in PID order. The local path mask
covers slots 0 through 31. Each call takes a fresh snapshot, so a number
can be reused between calls.

Update IOMan and SCF together. For terminal details, IOMan asks SCF for
the current options without waiting for a pending read or calling the
device driver. SCF owns the layout of its private path state.
