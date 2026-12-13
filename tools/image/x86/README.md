# Pure Q9 x86 Image (`tools/image/x86/`)

Builds and boots a 100% Q9-native 32-bit x86 system image with a Q9Boot module stream at `/dd/q9boot` on the RBF IDE disk. QEMU's Multiboot loader reads that stream and loads its kernel module.

## Components (the kernel-first Q9 module stream is `/dd/q9boot`)

| Component | Source | Role |
|---|---|---|
| `kernel` | `kernel/kernel_x86/kernel.mod`, first in `q9boot` | File-backed image validated and loaded at 1 MiB; BSS is reserved separately and zeroed at entry |
| `platform` | `kernel/kernel_x86/platform.S` | x86 PIC/PIT platform operations, loaded and bound as a Q9 system module |
| `/dd/q9boot` | `kernel.mod` + the 14 boot modules | Unpadded, kernel-first concatenation of Q9 modules, matching the other ports' bootfile format |
| `q9boot.elf` | `kernel/kernel_x86/q9boot/` | QEMU Multiboot loader; receives the `/dd/q9boot` stream from the launcher, validates its modules, prepares free RAM ranges, and enters the kernel |
| `q9kernel.elf` | `kernel/kernel_x86/` (`release`) | Linked kernel image used to produce the flat `kernel` Q9 module |
| `init` | `tools/image/x86/init.S` | System configuration (`ioman`, `/term`, `/dd`, `sysgo`) |
| `ioman` | `ioman/ioman_common/` + `ioman/ioman_x86/` | Shared I/O manager core with x86 entry code |
| `scf`, `sc16550`, `null` | `manager/scf/scf_common/` + `manager/scf/scf_x86/`, `driver/scf/` | SCF file manager + COM1 16550 UART + null driver |
| `pipeman` | `manager/pipe/pipe_32/` + `manager/pipe/pipe_x86/` | Pipe file manager (`/pipe` anonymous & named FIFOs) |
| `rbf32` (module `rbf`), `rbata` | `manager/rbf/rbf_32/` + `manager/rbf/rbf_x86/`, `driver/rbf/ata_x86/` | RBF file manager + IDE/ATA PIO LBA28 block driver |
| `term`, `null`, `pipe`, `dd` | `tools/image/x86/desc_*.S` | Device descriptors (`/term`, `/null`, `/pipe`, `/dd`) |
| `sysgo`, `login`, `tsmon`, `q9sh` | `cmds/common/` + x86 entry code in `cmds/x86/` + `cmds/q9sh/q9sh.c` | Shared startup/session programs and interactive shell |
| `echo`, `mdir`, `mfree`, `procs` | `Q9-Tools/SYSTEM/` | Core system utilities, linked with the shared Q9 runtime |
| `dir`, `list`, `copy`, `del`, `makdir` | `Q9-Tools/SYSTEM/` | RBF file & directory utilities, linked with the shared Q9 runtime |
| `disk.img` (`/dd/q9boot`, `/dd/CMDS/`, `/dd/SYS/`) | `tools/image/x86/mk_rbf_disk.py` | 2 MiB Q9 RBF IDE disk image with the boot module stream at its root |

All x86 modules are compiled with `clang --target=i386-unknown-none-elf -fpie -fvisibility=hidden -fno-jump-tables` and verified to contain **zero absolute relocations and zero GOT entries**.

## Usage

```sh
# Build image (q9boot, q9boot.elf, bootfile, disk.img, bootfile.manifest)
sh tools/image/x86/mk_x86_image.sh /tmp/q9x86-image

# Boot interactively in QEMU with IDE RBF disk (exit QEMU with Ctrl-A X)
sh tools/image/x86/run_x86_qemu.sh /tmp/q9x86-image

# Run automated QEMU smoke test (42 checks, with timeout)
sh tools/image/x86/test_x86_image.sh
```
