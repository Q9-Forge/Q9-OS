# scf – terminal file manager

German version: [README_de.md](README_de.md)

`scf` handles character devices (terminals): line editing for `Q$ReadLn` (backspace, delete
line, echo, pause, upper case), `Q$WritLn` with line feed, the option table (`SS_Opt`), signals
for interrupt and quit keys and one user per device at a time. Interface: [docs/abi.md](docs/abi.md).

| File | Content |
|---|---|
| `scf_common/stream.h` | shared editing, case mapping, echo and record output |
| `scf_common/native.c` | native request binding for ARM64 and RV64 |
| `scf_common/q9scf.c` | shared 32-bit file manager, built for x86 and ESP32 |
| `tools/image/x86/build_manager.sh` and `scf_esp32/` | port entry tables and kernel-call adapters |
| `scf_68k/q9scf.c` | the 68k file manager in C |
| `scf_68k/q9scf_68k_entry.a` | module header, entry table, driver and kernel adapters |
| `build.sh` | build with the QCC chain (module `build/scf`, owner 0.0) |

Test: `manager/tests/run_io_chain_test.sh`.
