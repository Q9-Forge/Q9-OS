# Shared kernel code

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
