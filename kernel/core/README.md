# Shared kernel code

The modern ports share this code. Paths in the table are relative to
this directory.

| Shared source | Consumers | Responsibility |
|---|---|---|
| `module_bytes.h`, `module_format.h`, `crc24.h`, `../../tools/q9build/module_format.py` | x86, ESP32, ARM32, x86-64, ARM64, RV64 | Little-endian header fields, parity and CRC-24. The port selects the sync word and loader checks. |
| `q9k_module.c`, `q9k_moddir.c`, `q9k_arena.c`, `q9k_string.c`, `scheduler.h` | x86, ESP32, ARM32, x86-64, ARM64, RV64 | Module metadata, directory, memory arena, strings, ready and wait queues, priority aging and timeslices. |
| `sources.txt` and `q9k_services.c` | x86, ESP32, ARM32, x86-64, ARM64, RV64 | Common kernel build list, typed services, process creation and child cleanup. |
| `../paramblock/sources.txt` and the listed C files | x86, ESP32, ARM32 | Parameter-block kernel, including process lifecycle, traps, scheduler and system services. |
| `../../tools/q9build/modfix.c`, `module_header.inc`, `../../tools/image/common/` | x86, ESP32 | Host module finalization, assembly header and startup descriptors. |
| `../native/` | x86-64, ARM64, RV64 | Native 64-bit kernel entry, process runtime, syscall dispatch, services, execution ABI. |
| `fdt/`, `../../tools/q9build/init_module.py`, `../../tools/q9build/device_descriptor.py` | ARM64, RV64 | Firmware memory discovery and native module builders. |

The parameter-block and native register interfaces have separate dispatch
and process state. Put shared policy below those interfaces. Keep hardware
access, context switches, trap instructions and register assignments in the
ports. The 32-bit port supplies `q9_port.h` and implements `q9k_port_api.h`.
The native ports supply `native_cpu.h`, `native_call.h` and architecture hooks.
The legacy Q9X and Q9A prefixes remain in public types and functions.

IOMan path assignment, inheritance, and device-name policy live in
`ioman/core/paths.h`. Both bindings use `ioman/core/aliases.h` and share manager and driver linking
in `ioman/core/attachment.h`. The attachment transaction handles rollback and publication for
parameter-block devices and native console, pipe, remote, and storage devices.
Each binding provides its descriptor layout, manager calls and device
registration. Native pipe and remote attachments can be released once their
paths and jobs drain. Older resident managers and drivers can still attach.
The updated managers and drivers provide the cleanup callbacks for detach.

FAT32 uses `manager/fatfm/fatfm.c` in both bindings. The parameter-block
adapter translates calls to the same file jobs as native IOMan. The modern
pipe adapters share the FIFO, names, and endpoint references in
`manager/pipe/pipe_common/pipe.c`. SCF shares stream editing, byte transfer
and output policy in `manager/scf/scf_common/stream.h`. Waiting, interrupts
and partial record storage stay with each SCF binding. RBF's portable
parameter-block manager and its format decoder live in
`manager/rbf/rbf_common/` and `manager/rbf/common/`. The 68k RBF manager
has its own implementation. SATA and SD images on the Mac Pro, Dell, and Pi boards use FAT32.

Shared window commands live in `Q9-Tools/SYSTEM/`. The Pi and PC
builders select demos from `tools/image/common/windows/`. The packaging
helpers in `tools/image/common/procedures.py` write CR-terminated records.

## Internal service interface

The parameter-block and native builds compile the files in `sources.txt`. Add portable
implementations there. The parameter-block kernels also compile the files in
`../paramblock/sources.txt`. The public service numbers and binary layouts remain local
to each ABI.

The entry points in `q9k_services.h` take decoded values and kernel-owned
objects. They return positive OS-9 error codes. The register binding negates
errors on return. Each binding handles its own user address checks, translates owner
credentials and updates its scheduler or descriptor state afterward.

- Memory requests, whole-block returns and process cleanup share one block
  representation. The caller chooses whether to clear a grant, request the
  largest block or retry after reclaiming modules. A failed return preserves
  the ownership record. The native binding cancels pending reads after a
  successful return.
- Module linking checks the requested type and optional language before
  running the binding's access check and acquiring a directory reference.
- Changing priority also resets age. Signal masking supports both the
  saturating 16-bit level and the checked 32-bit level. Both runtimes share
  signal queue storage operations, FIFO order and system-signal reservation.
  The parameter-block ABI always reserves a slot for a system signal. The
  native ABI reserves it only while no system signal is queued.
- `q9k_sleep.h` converts fractional requests with 64-bit intermediates.
  Parameter-block callers round up. Native callers round down and exclude
  the current tick. The zero fractional request remains a one-tick request
  for parameter blocks and indefinite for the native ABI.

Both runtimes use the same process creation sequence, image size checks and
child cleanup. Each binding supplies allocation and context setup, implements
its wait and signal frames, and applies its module and path ownership rules.

Run the cross-port checks from the repository root. The ARM64 integration
tests also exercise the native bindings in QEMU. The module loading test
needs a DriveWire server with typed RFM delete support (DriveWire
`96757f5` or equivalent). Set `Q9A_DRIVEWIRE_SERVER` to its executable.

```sh
sh kernel/tests/run_services.sh
python3 kernel/tests/module_format_test.py
sh manager/tests/run_shared_io_tests.sh
sh kernel/ports/x86/tests/build_host_tests.sh
```

## Boot memory

`boot_memory.h` defines the loader RAM handoff used by x86, ARM64, 68k and ESP32.
It is byte encoded, big endian, and does not require stdint.h or 64-bit C arithmetic.

The 16-byte header contains magic `Q9M1` (u32), version 1 (u16), record size 24
(u16), record count (u32, maximum 64), and total used bytes (u32). Each record
contains physical base (u64), byte length (u64), capabilities (u32) and lifetime
(u32). Capability bits are byte-addressable RAM (1), executable RAM (2), and
DMA-capable RAM (4). Lifetime 0 is free at entry; lifetime 1 requires explicit
reclamation after the owner has stopped using it. Current allocators consume only
byte-addressable, immediately free records.

Records must be sorted, disjoint, nonempty and aligned for the receiving allocator.
The shared validator rejects malformed versions/sizes, unsupported flags, overlaps,
address overflow and ranges outside the target address limit before allocation begins.
Loader stages exclude boot images, active stacks, handoff records and platform reservations.

Port adapters:

- x86: `../ports/x86/boot/multiboot.c` normalizes the Multiboot firmware handoff before KernelMain.
- ARM64: `../ports/arm64/boot/environment.c` converts the firmware device tree; environment ABI is 2.
- 68k: `../kernel_68k/q9m68k_boot.c` adapts the existing ROM's RAM size and loaded Q9Boot list before CInit.
- ESP32: `../ports/esp32/boot.c` reads RBF Q9Boot and prepares the board's safe RAM regions before entry.

The 68k compatibility stage remains packaged with the kernel for the existing ROM;
the allocator itself no longer derives a map from the ROM registers. ROM/firmware
adapters can later be moved into independent loaders without changing the RAM record format.

Host regression: compile and run `../tests/boot_memory_test.c` with a C89 compiler.

## Resident image regression

The QEMU suites use `tools/image/common/resident_integrity.py` to run
`ident -q -m` on each resident module before and after exercising runtime
state. They check both CRC and header parity and compare the stored CRCs of
modules present at both checkpoints. When the directory command exits and
unloads itself, the test validates its sealed disk copy.

GitHub Actions runs the six QEMU checks and the 68k host check on every
pull request in the [Resident module integrity workflow](../../.github/workflows/resident-integrity.yml).
For a local run with the port's toolchain installed, use
`bash kernel/tests/run_resident_integrity.sh <port>`.
The underlying QEMU entry points are listed below.

| Port | QEMU test |
|---|---|
| x86 | `kernel/ports/x86/tests/test_integrity.py` with a build from `tools/image/x86/mk_x86_image.sh` |
| x86-64 | `kernel/ports/x86_64/test_uefi.py` with the native SATA build and OVMF firmware directory |
| ARM32 | `kernel/ports/arm32/test_integrity.py` with a staged Pi Zero SD build |
| ARM64 | `kernel/ports/arm64/tests/signal_test.py` |
| RV64 | `kernel/ports/riscv64/test_integrity.py` with the DriveWire server and RV64 toolchain |
| ESP32 | `kernel/ports/esp32/tests/system_test.py` with the ESP32 flash build and Espressif QEMU |

The legacy 68k module-directory host test compares the sealed bytes of every
fixture module and verifies their CRCs after directory operations. Its
machine-level tests use the separate FLUX environment.
