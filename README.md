# Q9-OS

Q9-OS is the operating system of the Q9 system: an independent, modular
kernel for several CPUs, open to new Q9-specific components.

Q9 runs existing programs and system modules written for OS-9/68K and
OS-9000 unchanged. Q9 contains no code of those systems; its kernel is
written independently. OS-9 and OS-9000 are trademarks of their
respective owners.

German version: [README_de.md](README_de.md)

## Repository layout

- `kernel/` — the Q9 kernel
  - `kernel_arm64/` — ARM64 development port for QEMU virt: EL0 shell, modules and preemptive processes
  - `kernel_x86/` — kernel for 32-bit x86
  - `kernel_68k/` — kernel for 68k (to follow)
  - `kernel_common/` — portable kernel implementations shared by x86, ARM64 and ESP32
- `ioman/` — I/O manager (module `ioman`), prototype
  - `ioman_common/` — CPU-independent part (empty for now)
  - `ioman_68k/` — 68k part
- [`manager/`](manager/README.md) — file managers for disks, remote files, terminals, pipes and audio
- `driver/` — device drivers, grouped by device class (`block/qata` for ATA/CF)
- `include/` — shared interface definitions (`q9io_x86.h`: I/O interface)
- `tools/` — helper programs (`mkdesc.py`: device descriptors)
- [`cmds/`](cmds/README.md) — startup, shell, session programs and kernel diagnostics
- [`lib/q9rt/`](lib/q9rt/) — shared Q9 user runtime
- `docs/networking/` — proposed TCP/IP service architecture

CPU-independent code goes to `kernel_common/`, `ioman_common/` and so on;
CPU-specific code, in C or assembler, stays in the CPU directories
(`kernel_68k/`, `ioman_68k/`, ...).

## Building

Components with a `q9makefile` are built with `qmake` from the Q9 SDK,
from the repository root or from any directory below it; each level
passes the target on to the directories listed in `SUBDIRS`:

```sh
export Q9SDK=/path/to/Q9SDK
qmake             # build
qmake test        # build and run the tests
qmake clean
```

The x86 kernel and the I/O manager still have their own scripts; see
their READMEs.

## Status

The project is under active development. The x86 kernel boots in QEMU,
runs processes from modules and offers the complete Q9 service set; see
[`kernel/kernel_x86/README.md`](kernel/kernel_x86/README.md). The 68k
kernel moves here next.

## License

MIT, see [LICENSE](LICENSE).
