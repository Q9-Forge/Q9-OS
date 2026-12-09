# Pure Q9 x86 Image (`tools/image/x86/`)

Builds and boots a 100% Q9-native 32-bit x86 system image (Multiboot Q9Boot loader + validated Q9 kernel/module bundle + RBF IDE disk image) in `qemu-system-i386` with **zero third-party or reference binaries**.

## Components (Q9Boot loads the `kernel` module and 14 boot modules from `q9bundle`, plus the RBF `disk.img`)

| Component | Source | Role |
|---|---|---|
| `kernel` | `kernel/kernel_x86/kernel.mod`, packaged first in `q9bundle` | File-backed image validated and loaded by Q9Boot; BSS is reserved separately and zeroed at entry |
| `platform` | `kernel/kernel_x86/platform.S` | x86 PIC/PIT platform operations, loaded and bound as a Q9 system module |
| `/dd/SYS/q9boot.elf` | `kernel/kernel_x86/q9boot/`, stored in `disk.img` | Multiboot bootstrap; validates the bundle, prepares free RAM ranges, copies the kernel module to 1 MiB, and enters it |
| `/dd/SYS/q9bundle` | `kernel.mod` + the 14 boot modules, stored in `disk.img` | Kernel module and startup module stream passed to Q9Boot |
| `q9kernel.elf` | `kernel/kernel_x86/` (`release`) | Linked kernel image used to produce the flat `kernel` Q9 module |
| `init` | `tools/image/x86/init.S` | System configuration (`ioman`, `/term`, `/dd`, `sysgo`) |
| `ioman` | `ioman/ioman_common/` + `ioman/ioman_x86/` | Shared I/O manager core with x86 entry code |
| `scf`, `sc16550`, `null` | `manager/scf/scf_common/` + `manager/scf/scf_x86/`, `driver/scf/` | SCF file manager + COM1 16550 UART + null driver |
| `pipeman` | `manager/pipe/pipe_32/` + `manager/pipe/pipe_x86/` | Pipe file manager (`/pipe` anonymous & named FIFOs) |
| `rbf`, `rbata` | `manager/rbf/rbf_32/` + `manager/rbf/rbf_x86/`, `driver/rbf/ata_x86/` | RBF file manager + IDE/ATA PIO LBA28 block driver |
| `term`, `null`, `pipe`, `dd` | `tools/image/x86/desc_*.S` | Device descriptors (`/term`, `/null`, `/pipe`, `/dd`) |
| `sysgo`, `login`, `tsmon`, `q9sh` | `cmds/common/` + x86 entry code in `cmds/x86/` + `cmds/q9sh/q9sh.c` | Shared startup/session programs and interactive shell |
| `echo`, `mdir`, `mfree`, `procs` | `Q9-Tools/SYSTEM/` | Core system utilities, linked with the shared Q9 runtime |
| `dir`, `list`, `copy`, `del`, `makdir` | `Q9-Tools/SYSTEM/` | RBF file & directory utilities, linked with the shared Q9 runtime |
| `disk.img` (`/dd/CMDS/`, `/dd/SYS/`) | `tools/image/x86/mk_rbf_disk.py` | 2 MiB Q9 RBF IDE disk image; `/dd/SYS/q9boot.elf` and `/dd/SYS/q9bundle` are stored with startup files |

All x86 modules are compiled with `clang --target=i386-unknown-none-elf -fpie -fvisibility=hidden -fno-jump-tables` and verified to contain **zero absolute relocations and zero GOT entries**.

## Usage

```sh
# Build image (q9boot.elf, q9bundle, bootfile, disk.img, bootfile.manifest)
sh tools/image/x86/mk_x86_image.sh /tmp/q9x86-image

# Boot interactively in QEMU with IDE RBF disk (exit QEMU with Ctrl-A X)
sh tools/image/x86/run_x86_qemu.sh /tmp/q9x86-image

# Run automated QEMU smoke test (42 checks, with timeout)
sh tools/image/x86/test_x86_image.sh
```
