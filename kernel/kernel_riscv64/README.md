# Q9 on RISC-V (QEMU `virt`)

Target: RV64IMA_Zicsr_Zifencei, QEMU `virt`, machine mode, 128 MiB RAM, and the emulated
16550 UART. The QEMU entry receives hart ID in `a0` and the firmware device
tree address in `a1`; unlike the ARM64 port this build starts in machine mode
when QEMU is run with `-bios none`.

The RV64 implementation must preserve the existing Q9 ARM64 64-bit module and
process ABI where it is architecture neutral, and use RISC-V-specific entry,
trap, context, timer, and command startup code where instruction/register
conventions differ. Shared validation, allocator, module directory, string,
and init parsing implementations are in `../kernel_common`.

RV64 modules use sync word `0x5652` (bytes `52 56`) so `ident` reports them as
RISC-V instead of grouping them with ARM's `0xFF79` modules. The revision-2
header layout and integrity checks remain shared.

The QEMU console driver is a native Q9 C character driver at
`../../driver/scf/sc16550/sc16550.c`. It implements the same character-driver
interface as `scpl011`, but accesses the QEMU 16550's MMIO registers directly
in C and polls input/output, so it needs no x86 port-I/O or PIC assembly.

The QEMU build boots the shared 64-bit kernel, platform and timer modules,
IOMan, SCF, the C 16550 driver, RFM and its shared DriveWire transport. The
boot stream contains `sysgo`; `q9sh` and Q9-Tools commands are loaded from
`/dd/CMDS` on demand.

On QEMU `virt`, `/dd` is a persistent host directory served through a modern
VirtIO console connected to the existing DriveWire server. The default
directory is `kernel/kernel_riscv64/build/rfm-share/DD`. Its contents survive
QEMU restarts. `run.sh` builds the image, stages commands, starts the server,
and launches QEMU. Set `Q9R_DRIVEWIRE_SERVER` if the server is not at the
default sibling `q9-host-bin/drivewire-server`; set `Q9R_DRIVEWIRE_PORT` to
change TCP port 65505. Pass a second argument to `run.sh` to choose another
persistent host share directory.

The build keeps ELF symbols and relocations under `build/modules` and produces
`build/q9riscv64.elf`.

Build and run:

```sh
sh kernel/kernel_riscv64/build.sh
sh kernel/kernel_riscv64/run.sh
```

Exit QEMU with **Ctrl-A**, then **X**. Files under the selected host share stay
in place after QEMU exits.
