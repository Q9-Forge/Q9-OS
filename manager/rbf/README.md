# rbf – disk file manager

German version: [README_de.md](README_de.md)

`rbf` manages files and directories on block devices: open, create, read, write, seek, delete,
directories (`Q$MakDir`, `Q$ChgDir`), allocation map, record locks, single-user files and the
path options that programs read with `SS_Opt`. The driver interface and the disk layout are in
[docs/abi.md](docs/abi.md).

| File | Content |
|---|---|
| `rbf_common/volume.h` | disk format, allocation, segments, directory records and path traversal over sector reads and writes |
| `rbf_common/q9rbf.c` | shared 32-bit file manager for x86 and ESP32 |
| `tools/image/x86/build_manager.sh`, `rbf_esp32/` | port-specific module entries and driver calls |
| `rbf_68k/q9rbf.c` | the 68k file manager in C |
| `rbf_68k/q9rbf_68k_entry.a` | module header, entry table, driver and kernel adapters |
| `build.sh` | build with the QCC chain (module `build/rbf`, owner 0.0) |

Test: `manager/tests/run_io_chain_test.sh` (emulator, together with scf and the drivers).
