# Pure Q9 x86 Image (`tools/image/x86/`)

Builds and boots a 100% Q9-native 32-bit x86 system image in `qemu-system-i386` with **zero third-party or reference binaries**.

## Components (13 Q9 modules + `q9kernel.elf`)

| Component | Source | Role |
|---|---|---|
| `q9kernel.elf` | `kernel/kernel_x86/` (`release`) | Multiboot x86 Q9 kernel |
| `init` | `tools/image/x86/init.S` | System configuration (`ioman`, `/term`, `sysgo`) |
| `ioman` | `ioman/ioman_x86/` | Q9 x86 I/O manager |
| `scf` | `manager/scf/scf_x86/` | Sequential Character File Manager |
| `sc16550` | `driver/scf/sc16550_x86/` | 16550 UART driver (COM1 `0x3F8`, IRQ 4 + RX ring buffer) |
| `null` | `driver/scf/null/null_x86/` | Null character driver |
| `term`, `n0` | `tools/image/x86/desc_{term,n0}.S` | Device descriptors (`/term`, `/n0`) |
| `sysgo` | `cmds/x86/sysgo_x86.c` | First user process; launches `q9sh` |
| `q9sh` | `cmds/x86/q9sh_x86.c` | Interactive Q9 shell (built-ins, redirection, `&`, external fork) |
| `echo`, `mdir`, `mfree`, `procs` | `cmds/x86/*_x86.c` | Standalone x86 user-state commands |

All x86 modules are compiled with `clang --target=i386-unknown-none-elf -fpie -fvisibility=hidden -fno-jump-tables` and verified to contain **zero absolute relocations and zero GOT entries**.

## Usage

```sh
# Build image (q9kernel.elf, bootfile, bootfile.manifest)
sh tools/image/x86/mk_x86_image.sh /tmp/q9x86-image

# Boot interactively in QEMU (exit QEMU with Ctrl-A X)
sh tools/image/x86/run_x86_qemu.sh /tmp/q9x86-image

# Run automated QEMU smoke test (21 checks, with timeout)
sh tools/image/x86/test_x86_image.sh
```
