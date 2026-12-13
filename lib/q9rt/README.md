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

For native-style window, audio and game programs on the PC, the private
module builder puts `paramblock/` ahead of the native include directory.
This selects the parameter-block adapter for `<programs/user.h>`.
