# Shared kernel code

Portable kernel implementations live here. Each kernel build compiles the
pieces that match its ABI and process model. The x86 directory keeps thin
forwarding files for old build and test paths; those files contain no
independent implementation.

| Implementation | Ports using the same source |
|---|---|
| loader RAM handoff, CRC-24 update, error/configuration records, Q9 process/global layouts, arena, module validation/directory, strings, init reader | x86, ARM64, ESP32 |
| formatter, 32-bit coldstart, process table/scheduler/task lifecycle, trap dispatch, debugger services, module loading, service dispatch, system-module startup, IRQ lists, events, locks, semaphores, alarms, information services and module-directory nodes | x86, ESP32 |

The common 32-bit sources include `q9x86_port.h`, selected from the target include path.
The shared trap-frame and port API live in `q9k_port_api.h`; x86 instructions and
register operations remain in the x86 adapter. The `q9k_` prefix identifies shared Q9 kernel code; these modules contain no x86 instructions. ARM64 keeps its own process and scheduler model for its native
64-bit ABI. Aligning that model with the shared implementation remains work.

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

- x86: `kernel_x86/boot/multiboot.c` normalizes the Multiboot firmware handoff before KernelMain.
- ARM64: `kernel_arm64/boot/environment.c` converts the firmware device tree; environment ABI is 2.
- 68k: `kernel_68k/q9m68k_boot.c` adapts the existing ROM's RAM size and loaded Q9Boot list before CInit.
- ESP32: `kernel_esp32/boot.c` reads RBF Q9Boot and prepares the board's safe RAM regions before entry.

The 68k compatibility stage remains packaged with the kernel for the existing ROM;
the allocator itself no longer derives a map from the ROM registers. ROM/firmware
adapters can later be moved into independent loaders without changing the RAM record format.

Host regression: compile and run `tests/boot_memory_test.c` with a C89 compiler.
