# Q9 user runtime

Programs that call Q9 services directly include `q9rt.h`. The same header
serves both calling conventions. The target build selects one implementation.

| Implementation | Targets | Service interface |
| --- | --- | --- |
| `q9rt.c` | x86, ESP32 | 32-bit parameter blocks and the port's syscall entry |
| `q9rt_native.c` | ARM64, RV64 | Native register calls through the target's `native_call.h` |

The shell and startup programs link these wrappers directly. Q9-Tools
provides the higher-level C runtime in `ports/common/`, including command-line
parsing and standard streams. Its parameter-block backend uses this library.

ARM64 and RV64 use `native/programs/user.h` with the CPU port’s `native_call.h`.

For native-style window, audio and game programs on the PC, the private
module builder puts `paramblock/` ahead of the native include directory.
This selects the parameter-block adapter for `<programs/user.h>`.

## Program entry and arguments

- `native_entry.c` passes the ARM64 and RV64 startup arguments to
  `q9_main_native` in either `sysgo` or `q9sh`.
- `x86/` and `esp32/` contain the entry code for their respective targets.
  The [x86 image tools](../../tools/image/x86/) build and package PC programs.
- `q9param.c` builds the argument block used by the shared shell and the
  68K session programs. `q9os.h` declares the 68K service interface
  implemented in `68k/q9os_68k.a`.

See [cmds](../../cmds/README.md) for program sources and build commands.
