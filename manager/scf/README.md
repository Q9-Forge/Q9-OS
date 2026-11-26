# scf – terminal file manager

German version: [README_de.md](README_de.md)

`scf` handles character devices (terminals): line editing for `Q$ReadLn` (backspace, delete
line, echo, pause, upper case), `Q$WritLn` with line feed, the option table (`SS_Opt`), signals
for interrupt and quit keys and one user per device at a time. Interface: [docs/abi.md](docs/abi.md).

| File | Content |
|---|---|
| `scf_68k/q9scf.c` | the file manager in C |
| `scf_68k/q9scf_68k_entry.a` | module header, entry table, driver and kernel adapters |
| `build.sh` | build with the QCC chain (module `build/scf`, owner 0.0) |

Test: `manager/tests/run_io_chain_test.sh`.
