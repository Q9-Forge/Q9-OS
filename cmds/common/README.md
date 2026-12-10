# Shared command code

`q9rt.c` and `q9rt.h` provide the Q9 32-bit user runtime used by x86 and ESP32 programs.
`sysgo.c`, `login.c`, and `tsmon.c` are shared command implementations. Port-specific module
entry and syscall trampolines remain under `cmds/x86/` and `cmds/esp32/`. The Q9 shell calls
the shared runtime directly from `cmds/q9sh/q9sh.c`.
