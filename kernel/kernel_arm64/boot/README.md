# Pi 400 SD boot

QEMU also uses the raw `q9boot` stream by default. Its ELF wrapper supplies
the stream in memory rather than reading SD; see the parent README. The
module parsing and validation below are shared by both platforms.

The native Pi build now produces a small `q9pi400.img` bootstrap and a separate
`q9boot` file. Firmware loads the bootstrap at `0x80000`. The bootstrap reads
`/q9boot` from primary MBR partition 1 (FAT32), copies the uninterpreted bytes
into the kernel load region, and transfers control to the fixed kernel entry.
It performs storage and buffer-bound checks, not module validation or RAM sizing.

`q9boot` is a concatenation of complete Q9 modules without padding: kernel first,
then the startup modules selected by `tools_build_modules.py`. The kernel validates
header parity and CRCs, places modules on page boundaries, validates their types
and native profiles, registers them, and starts the system. The loader supplies
normalized usable RAM from the firmware device tree and board reservations. The kernel has no FAT lookup or `q9boot` filename policy.
The existing runtime command-loading service is a separate facility.

The default SD build leaves all 28 utility commands out of the bootfile and stages them in
`CMDS`. Sysgo selects `/dd/CMDS` as the execution directory. The platform module, drivers, file manager,
IOMan, descriptors, init, shell remain available
in the bootfile. The FAT32 manager (`fatfm`), SD driver (`sdpi`) and disk
descriptor (`dd`) follow IOMan, ahead of console modules.

## Build and artifacts

From the repository root, with the existing LLVM tools on PATH:

```sh
Q9_TOOLS_ROOT=/path/to/Q9-Tools Q9_TINYUSB_ROOT=/path/to/q9-tinyusb \
Q9A_BOARD=pi400 sh kernel/kernel_arm64/build.sh kernel/kernel_arm64/build/sdboot
```

The files to install at the root of the first FAT32 partition are staged under
`build/sdboot/rootfs/DD/`:

- `q9pi400.img`: firmware-loaded bootstrap.
- `q9boot`: kernel and startup modules.
- `CMDS/`: disk commands, with no `.mod` suffix.

The staged `init.mod` is retained for existing tooling; the kernel uses the init
module inside `q9boot`. Existing firmware `kernel=q9pi400.img` and
`kernel_address=0x80000` settings remain valid. Stage `q9boot` and `CMDS` before
switching to the SD bootstrap. The USB `.q9u` package contains only the bootstrap;
it does not install the other files onto SD. The existing RAM-update launcher is unchanged. For installation directly from
running Q9, see [USB SD installation](../pi400/native/INSTALL.md).

For a self-contained recovery build, explicitly set `Q9A_BOOT_SOURCE=embedded`
and use a different output directory. That path retains the previous embedded
module loader and all resident commands by default.

## Boot contract

The bootstrap reads at most 1 MiB into `0x800000`, copies the bytes to `0x200000`,
and enters at `0x200800`. The linker asserts that this entry has not moved.
The raw handoff supplies a magic, buffer pointer, byte length and early-console
callback. A versioned environment supplies memory/scratch bounds and the
preserved firmware DTB as an opaque platform context. The bootstrap never reads an
OS-9 module header. The untouched staging copy lets the kernel clear its own BSS
before processing the stream. Kernel entry must therefore be intact enough to
execute its validation code; this is not authenticated boot.

The kernel uses `0x100000..0x200000` for the handoff and page-aligned boot modules,
with a limit of 128 modules including the kernel. All these regions lie within
the low 16 MiB already reserved by the native memory manager. The bootstrap's
code, DTB copy, BSS and stack are link-checked to end below `0x100000`.

## QEMU virt layout and RAM

QEMU `virt` copies its 1-MiB device tree to the start of RAM (`0x40000000`)
only when the ELF image leaves that space free; with ELF images, `x0` is zero.
The virt loader therefore starts at `0x40100000`:

| Range | Use |
|-------|-----|
| `0x40000000..0x40100000` | QEMU device tree |
| `0x40100000..0x40200000` | loader, its page tables and stack |
| `0x40200000..0x40300000` | handoff and boot modules |
| `0x40300000..` | kernel (at most 6 MiB including BSS and stack) |
| `0x40900000..` | raw `q9boot` stream (at most 1 MiB) |

The loader reads the memory nodes, `/memreserve/` entries and reserved-memory
nodes with the Pi parser (`pi400/native/memory.c`). Like on Pi, everything
below `0x41000000` is excluded, and RAM above 4 GiB is not used. So
`-m 256M` gives `0x41000000..0x50000000`. With `Q9A_MMU=identity`, ranges
are trimmed to the 2-MiB blocks that `identity_mmu.c` maps; addresses outside
them stay unmapped. Without a valid device tree the loader falls back to the
128-MiB profile (`0x41000000..0x48000000`) and passes no firmware context.

## Verification

```sh
python3 kernel/kernel_arm64/tests/boot/boot_test.py kernel/kernel_arm64/build/sdboot/q9boot
python3 kernel/kernel_arm64/tests/boot/entry_test.py kernel/kernel_arm64/build/sdboot
python3 kernel/kernel_arm64/tests/boot/virt_memory_test.py
```

The host test uses the real read-only FatFs adapter against a fragmented FAT32
fixture under ASan/UBSan. It covers missing/truncated/oversized files, invalid
partitions, read failures and kernel CRC rejection, and checks that no disk bytes
change. The ARM64 test builds the shared test kernel and executes the exact same bytes
at the virt and Pi load addresses on QEMU virt/raspi4b. It verifies successful
entry, corrupt-module rejection and malformed environment rejection. It stops before
driver startup; physical Pi SD boot and disk-command execution still require
hardware confirmation.

`virt_memory_test.py` runs the loader's environment code on the host against
device trees dumped from QEMU (several `-m` sizes, a reservation, a missing
tree) with and without the identity MMU. It then boots both MMU variants with
different `-m` sizes and checks that `mfree` grows with the RAM. It needs the
DHF QEMU (`Q9A_DHF_QEMU`) and Q9-Tools (`Q9_TOOLS_ROOT`).
