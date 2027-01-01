# rbf – disk file managers

German version: [README_de.md](README_de.md)

Two file managers, both with the module name `rbf`, so that every device descriptor names `rbf`:
the 68k file manager (classic OS-9 RBF, file `rbf`) and the file manager of the 32-bit ports with
32-bit pointers (x86, ESP32; later RV32), which handles classic and OS-9000 RBF (file `rbf32`).

`rbf` manages files and directories on block devices: open, create, read, write, seek, delete,
directories (`Q$MakDir`, `Q$ChgDir`), allocation map, record locks, single-user files and the
path options that programs read with `SS_Opt`. The driver interface and the disk layout are in
[docs/abi.md](docs/abi.md).

| File | Content |
|---|---|
| `rbf_common/volume.h` | classic disk format, allocation per cluster, segments, directory records and path traversal over sector reads and writes |
| `rbf_common/q9rbf.c` | file `rbf32` (module `rbf`): shared 32-bit file manager for x86 and ESP32 |
| `tools/image/x86/build_manager.sh`, `rbf_esp32/` | port-specific module entries and driver calls |
| `rbf_68k/q9rbf.c` | module `rbf`: the 68k file manager in C |
| `rbf_68k/q9rbf_68k_entry.a` | module header, entry table, driver and kernel adapters |
| `build.sh` | build of the 68k module with the QCC chain (`build/rbf`, owner 0.0); `rbf32`: `tools/image/x86/build_manager.sh rbf` (x86 image), `kernel/ports/esp32/modules.py` (ESP32) |

## Native manager (ARM64, Pi 400)

`rbf_native/rbffm.c` builds the module `rbf` for the 64-bit ports. It includes the shared disk code
of `rbf_common/q9rbf.c` (classic and OS-9000 RBF) and implements the native block-manager
interface of `fatfm`: one instance per volume, sector I/O through the shared block driver, one MBR
primary partition or the whole device. On the Pi 400 the descriptor `/c0`
(`kernel/ports/arm64/pi400/native/c0.json`) names SD partition 2; `packaging/release.py --rbf-size`
adds it unformatted, and Q9-Tools `format /c0` creates the file system. `/c0@` opens the raw
partition for `format`; raw writes into a FAT partition are refused.
`/dd` of the Pi 400 is `/c0` when this volume holds a complete system (`startup`, `CMDS/q9sh` and
`SYS/q9ready` with the text `Q9ROOT1`), otherwise the FAT partition `/sd0`. `q9boot` and `q9pi400.img`
always stay on `/sd0`, because the firmware and the loader read only FAT; `ddsync` and `scp` update
them there. OS-9000 time stamps come
from the system clock and stay 0 until the clock is set. Host test:
`python3 kernel/ports/arm64/tests/rbf/manager_test.py` (needs the Q9-Tools `rbf` tool).

Test: `manager/tests/run_io_chain_test.sh` (emulator, together with scf and the drivers).

The 32-bit manager also recognizes little- and big-endian OS-9000 RBF with 512-byte blocks: it reads, creates, writes, renames and deletes files and directories there (SetStat: SS_Size and SS_Rename). Directory entries keep their native 64-byte format, which Q9-Tools `dir` supports. The 68k manager refuses OS-9000 volumes with error 249 (bad type). Details and host tests: [common/README.md](common/README.md).
