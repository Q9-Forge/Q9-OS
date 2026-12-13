# Parameter-block IOMan

x86 and ESP32 build the same C files in this directory. They share
[path helpers](../core/paths.h) with the native implementation. The caller's
privilege comes from the logical frame interface in `q9_port_frame.h`.

The [x86 build](../../tools/image/x86/build_ioman.sh) links the
[x86 entry](../../kernel/ports/x86/ioman_entry.S). The
[ESP32 build](../../kernel/ports/esp32/modules.py) uses an
[Xtensa entry](../../kernel/ports/esp32/ioman_entry.S) and
[call adapters](../../kernel/ports/esp32/ioman_calls.c).
