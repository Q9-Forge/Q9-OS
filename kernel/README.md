# Q9 kernel

German version: [README_de.md](README_de.md)

Kernel of the Q9-System for several CPUs, with as much shared C code as possible.

| Directory | Content | State |
|---|---|---|
| `kernel_x86/` | Q9 kernel for 32-bit x86 | present, see [`kernel_x86/README.md`](kernel_x86/README.md) |
| `kernel_esp32/` | Q9 kernel for Espressif ESP32 | present, shares the 32-bit core with x86 |
| `kernel_68k/` | Q9 kernel for 68k | present, see [`kernel_68k/README.md`](kernel_68k/README.md) |
| `kernel_arm64/` | ARM64 port for QEMU virt | EL0 shell, modules and preemptive processes; [scope and commands](kernel_arm64/README.md) |
| `kernel_common/` | shared kernel implementations and the 32-bit x86/ESP32 core | boot handoff, coldstart, process/trap/service core, managers, module loading; ARM64 uses the portable subset |
| `docs/` | architecture and internal ABI | [`docs/kernel_architecture.md`](docs/kernel_architecture.md) (draft) |

## Rules

- The code is written on its own. It does not equal any other kernel and does not come from one.
- Comments and documents speak of the Q9-System. Names of services and errors: `Q$Name` /
  `QErr$Name` in text, `Q9_SVC_…`, `Q9_IO_…`, `Q9_ERR_…` in code; the numbers are fixed by the
  Q9 interface so that existing programs run.
- Shared behavior goes to `kernel_common/`; CPU mechanisms and frame layouts stay in port adapters.
  The x86 and ESP32 builds select `q9x86_port.h` explicitly. What moves to `kernel_common/` follows the open decisions in
  [`docs/kernel_architecture.md`](docs/kernel_architecture.md), section 21.
