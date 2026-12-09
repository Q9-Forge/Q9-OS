# Pure Q9 x86 Image (`tools/image/x86/`)

Builds and boots a 100% Q9-native 32-bit x86 system image (Multiboot kernel + Q9 module directory + bootfile + RBF IDE disk image) in `qemu-system-i386` with **zero third-party or reference binaries**.

## Components (14 bootfile Q9 modules, including `platform`, plus the `kernel` module in `q9kernel.elf` and RBF `disk.img`)

| Component | Source | Role |
|---|---|---|
| `kernel` | Q9 module header embedded in `kernel/kernel_x86/q9kernel.elf` | Live Q9 system module for the x86 kernel image |
| `platform` | `kernel/kernel_x86/platform.S` | x86 PIC/PIT platform operations, loaded and bound as a Q9 system module |
| `q9kernel.elf` | `kernel/kernel_x86/` (`release`) | Multiboot x86 kernel image; its embedded `kernel` module is scanned and linked at boot |
| `init` | `tools/image/x86/init.S` | System configuration (`ioman`, `/term`, `/dd`, `sysgo`) |
| `ioman` | `ioman/ioman_common/` + `ioman/ioman_x86/` | Shared I/O manager core with x86 entry code |
| `scf`, `sc16550`, `null` | `manager/scf/scf_common/` + `manager/scf/scf_x86/`, `driver/scf/` | SCF file manager + COM1 16550 UART + null driver |
| `pipeman` | `manager/pipe/pipe_32/` + `manager/pipe/pipe_x86/` | Pipe file manager (`/pipe` anonymous & named FIFOs) |
| `rbf`, `rbata` | `manager/rbf/rbf_32/` + `manager/rbf/rbf_x86/`, `driver/rbf/ata_x86/` | RBF file manager + IDE/ATA PIO LBA28 block driver |
| `term`, `null`, `pipe`, `dd` | `tools/image/x86/desc_*.S` | Device descriptors (`/term`, `/null`, `/pipe`, `/dd`) |
| `sysgo`, `login`, `tsmon`, `q9sh` | `cmds/common/` + x86 entry code in `cmds/x86/` + `cmds/q9sh/q9sh.c` | Shared startup/session programs and interactive shell |
| `echo`, `mdir`, `mfree`, `procs` | `Q9-Tools/SYSTEM/` | Core system utilities, linked with the shared Q9 runtime |
| `dir`, `list`, `copy`, `del`, `makdir` | `Q9-Tools/SYSTEM/` | RBF file & directory utilities, linked with the shared Q9 runtime |
| `disk.img` (`/dd/CMDS/`, `/dd/SYS/`) | `tools/image/x86/mk_rbf_disk.py` | 2 MiB Q9 RBF IDE disk image (`hello`, `ident`, `date`, `tmode`, `login`, `tsmon`, `startup`, `password`, `motd`) |

All x86 modules are compiled with `clang --target=i386-unknown-none-elf -fpie -fvisibility=hidden -fno-jump-tables` and verified to contain **zero absolute relocations and zero GOT entries**.

## Usage

```sh
# Build image (q9kernel.elf, bootfile, disk.img, bootfile.manifest)
sh tools/image/x86/mk_x86_image.sh /tmp/q9x86-image

# Boot interactively in QEMU with IDE RBF disk (exit QEMU with Ctrl-A X)
sh tools/image/x86/run_x86_qemu.sh /tmp/q9x86-image

# Run automated QEMU smoke test (42 checks, with timeout)
sh tools/image/x86/test_x86_image.sh
```
