# Shared session programs

`sysgo.c`, `login.c` and `tsmon.c` implement startup and session management.
The shell lives in [q9sh/](../q9sh/). The shared [user runtime](../../lib/q9rt/)
provides Q9 service calls. Port entry points remain in `cmds/x86/` and
`cmds/esp32/`.

`programs/commands.c` and its test headers build the kernel diagnostics
`fault` and `probe`. General-purpose commands come from Q9-Tools.
