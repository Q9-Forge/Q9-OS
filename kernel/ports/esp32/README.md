# Q9 on the original ESP32

This target compiles the repository's Q9 C kernel, IOMan, SCF, pipe manager,
RBF, system startup, and shell for the Xtensa LX6. User commands are compiled
directly from the sibling Q9-Tools repository. It boots directly
from SPI flash without FreeRTOS. ESP32-specific code supplies ROM startup,
cache mapping, exception/context switching, timer interrupts, UART0, and the
native module/service calling convention. The second CPU remains stopped.

## Build and run

Use Espressif's `xtensa-esp32-elf-gcc` toolchain (tested with GCC 14.2.0,
esp-14.2.0_20250730), Python 3.9 or later, a host C compiler, and esptool 4.8.1.
Set `Q9E_CC` to the compiler's absolute path if it is not on PATH. The build
requires the sibling `../Q9-Tools` checkout with `ports/esp32`; set
`Q9_TOOLS_ROOT` to use another location. Build with:

```sh
python3 -m venv kernel/ports/esp32/build/venv
kernel/ports/esp32/build/venv/bin/pip install esptool==4.8.1
kernel/ports/esp32/build/venv/bin/python kernel/ports/esp32/build_all.py
```

The output `build/q9esp32-flash.bin` is a complete 4 MiB image. It requires an
original ESP32 with at least 4 MiB flash; ESP32-S2/S3/C3 are different targets.
UART0 uses the ROM's 115200 baud console setting (8N1).

For Espressif QEMU (tested with esp_develop_9.2.2_20250817):

```sh
export Q9E_QEMU=/path/to/qemu-system-xtensa
python3 kernel/ports/esp32/tests/system_test.py
"$Q9E_QEMU" -M esp32 -nographic -drive file=kernel/ports/esp32/build/q9esp32-flash.bin,if=mtd,format=raw,snapshot=on
```

For hardware, identify the board's `/dev/cu.*` port first. This command replaces
its firmware and flash contents. Save any existing firmware before using it:

```sh
kernel/ports/esp32/build/venv/bin/python -m esptool --chip esp32 --port /dev/cu.BOARD write_flash 0 kernel/ports/esp32/build/q9esp32-flash.bin
screen /dev/cu.BOARD 115200
```

Validated on an ESP32-D0WDQ6 revision 1 with 4 MiB flash: the separate platform
module, all 16 Q9Boot module CRCs, relocatable commands copied to another file,
more than 32 KiB of writes surviving a hardware reset, runtime, memory and
process tests. QEMU additionally covers malformed relocation tables and
rejection of missing/corrupt Q9Boot or platform modules. `porttest` checks that a
CPU-bound child can be preempted, killed, and reaped, plus child exit status.

## Update installed commands

Install a full image containing the reset-capable platform module, `reboot`
and `ddsync` once. For later command updates, rebuild, close the serial
terminal and run the sender from the Q9-OS root with the shell idle.

```sh
kernel/ports/esp32/build/venv/bin/python kernel/ports/esp32/build_all.py
python3 tools/image/ddsync.py esp32 --port /dev/cu.usbserial-0001 --reboot
```

The sender checks each disk command's module type, name, length and CRC,
then sends only changed content. `S` means unchanged and `W` means installed
after readback. The receiver only accepts direct children of `/dd/CMDS`
up to 24 KiB each. It never prunes other files. If a previous update left
a matching `.new` or `.old` sibling, inspect it before retrying. Publication
uses two renames, so avoid disconnecting power while a write is in progress.

Omit `--reboot` to skip the final software reset. Some serial adapters
reset the board when a connection opens. A running program such as `q9sh`
continues using its loaded code until restarted.

The loader finds `/f0/Q9Boot` through the RBF root and requires its first
sector to be 128 (flash offset `0x20000`). Check it with `ident /dd/Q9Boot`.
Changes to resident modules or the loader require a separate full flash,
which replaces the volume. Save any files you want to retain first.

With `Q9E_QEMU` set, run `python3 kernel/ports/esp32/tests/sync_test.py`
to exercise the protocol, failed transfers, reset and persistence on a snapshot.

## Command sources

The parameter-block profile selects the shared commands from
`Q9-Tools/ports/common/commands.json` and installs them in `/DD/CMDS`.
x86, ARM64 and RV64 use the same manifest. `sysgo` is the only program in Q9Boot; `q9sh`, `login`, and
`tsmon` also reside on disk and load on demand. Session programs release their
load reference after forking the child.

This is the currently buildable native set, not the entire Q9-Tools repository.
`ports/common/profiles.json` records remaining command dependencies. Networking,
media hardware and debugger services are not supplied by this packaging change;
`debug` builds but cannot debug ESP32 or x86 processes without those services.

`Q9-Tools/ports/esp32` adapts the shared freestanding runtime to Q9's
parameter-block calls. ARM64, x86 and ESP32 include the same portable implementation
from `Q9-Tools/ports/common` for formatting, strings, stdio, allocation, calendar
conversion and argv parsing; only service entry and state storage are port-specific.
Each process has private runtime state held through
reserved register a12. Commands use the existing argv parser (up to 1024 bytes
and 32 arguments on ESP32), including quoting and escapes. There is no global
writable command storage shared between processes. `dir` has room for 512 entries.

Try `echo -n "two words" three`, `mdir -u`, `mfree -e`, `dir -e /dd`,
`copy -v /dd/SYS/motd /dd/message`, and `ident -m echo`. Canonical `list`
requires filenames; for a text pipeline use `echo hello | echo -z`.
`ident` checks both header parity and the module CRC trailer. `kernel` is the
actual flash-resident kernel image with a Q9 header and CRC, registered and held
by the system process. `mdir` enumerates module-directory slots (boot/load order)
and `mdir -e` prints eight-digit addresses on ESP32. The legacy name-ordered
Q$GModDr edition 1 remains available; this adapter requests edition 3, which adds a resumable node cursor so extra
subdirectories cannot truncate the module listing. Editions 1 and 2 are unchanged.

## RAM accounting

The current image manages about 305 KiB of byte-accessible internal RAM. With
sysgo, q9sh, the mounted flash filesystem, and mfree running, the QEMU test reports
about 165 KiB free. `mfree -e` shows the total and remaining free segments; its
own allocations are included in the measurement.

The allocator covers these ranges (end addresses are exclusive):

| Start | End | Use |
| --- | --- | --- |
| 0x3ffae6e0 | 0x3ffb0000 | RAM above low ROM data |
| kernel data end reported by Q9Boot | 0x3ffdc000 | Main data RAM after kernel globals |
| 0x3ffe0440 | 0x3ffe3f20 | Reclaimed ROM startup-stack RAM |
| 0x3ffe4350 | 0x40000000 | Remaining data/instruction-alias RAM |

The ROM data reservations follow [Espressif's ESP32 memory layout](https://github.com/espressif/esp-idf/blob/v5.4.3/components/heap/port/esp32/memory_layout.c).
The boot/system stack keeps 16 KiB at 0x3ffdc000–0x3ffe0000. Instruction-only
and cache RAM are not added to the byte allocator; instruction aliases are not
counted twice. Each user process currently also reserves a 16 KiB kernel stack
in addition to its module data and user stack. `porttest` allocates, writes,
re-reads and frees over 128 KiB and checks that the free-memory count recovers.

`procs` MemSiz reports the process image, user and kernel stacks, descriptor/data
records and outstanding SRqMem blocks. Shared module text, global tables and
IOMan-owned storage are excluded, so adding process rows does not equal total
used RAM. Unavailable age, preemption and byte counters display `-`.

## Current architecture and limits

The shared sources retain their historical `q9k_` filenames. The ESP32 build
compiles the same `../../core` and `../../paramblock` C files as x86 and selects its CPU adapter and
128-byte saved-frame layout through the include path. Xtensa instructions, flash
relocation and interrupt entry stay in `ports/esp32`. The native ABI uses call0
and 16-byte stack alignment. The existing Q9 parameter blocks and service
dispatcher are retained. Eight process slots, 32 module slots, and smaller
per-process resource tables fit internal RAM.

Native command files are ordinary RBF files, including fragmented files. Q$Load
validates the sealed QXR1 image and its explicit relocation table, copies text to
instruction RAM and constants to data RAM, then applies absolute-pointer fixups.
PC-relative instructions stay within the relocated text. The original sealed
module remains available to `ident`. The shell releases its load link after
forking, and the last unlink returns the module, constants and instruction RAM.
Commands can be copied, deleted and reinstalled without relinking for a disk
address. Concurrent processes share a loaded command. Instruction RAM is finite;
loading fails cleanly if no sufficiently large block remains.

`driver/system/esp32/platform.c` builds the boot-resident system module
`platform`. It owns UART output, timer control, idle/halt and physical flash
writes, including the windowed ROM bridge. The loader requires its presence and
valid CRC; the kernel validates its ABI and callbacks and pins it in the module
directory. Its private state is allocated using the size in its module header.
`kernel/ports/esp32/platform.c` binds this interface; `cpu.c` retains Xtensa
exception dispatch and native calls. CPU vectors and context switching remain
part of the kernel.

`/term` is UART0, `/null` is the null device, `/pipe` uses Q9's pipe manager, and
SYSGo aliases `/dd` to `/f0`. The `f0` descriptor uses Q9's RBF manager
over a persistent 3.9375 MiB flash volume.
The kernel writes complete 4 KiB erase blocks from a RAM buffer, preserving
adjacent sectors, flushing caches and verifying the result. Writes are synchronous;
there is no 16 KiB overlay limit. This simple backend has no wear leveling or
power-failure transaction journal.

The root contains `Q9Boot`, `CMDS` and `SYS`. The ROM-loaded bootstrap locates
`Q9Boot` through the RBF root directory, validates the kernel CRC and enters the
kernel entry recorded in its module header. The kernel copies its IRAM code from
the bootfile before enabling its vectors. All 16 bootstrap modules come from that
file; utilities in `/dd/CMDS` are absent from the initial module scan and load on
demand through Q$Load. The loader passes the common versioned RAM block list;
the kernel no longer supplies a board RAM map.

Q9Boot is a contiguous module stream at flash 0x20000: the kernel followed
immediately by platform, configuration and device modules, ending with `sysgo`. Boot modules are
linked consecutively; there are no 64 KiB gaps. `ident /dd/Q9Boot` walks every
module normally. Q9Boot itself remains linked to this flash address; movable
command loading does not make the bootfile relocatable.

The loader also reports the instruction-only RAM after the kernel vectors.
The kernel's instruction allocator consumes that bank separately from byte RAM;
`mfree` reports the byte-addressable arena. The platform's ROM flash routines
reuse 0x40080000–0x40084000 after the ROM loader has handed off. Neither that
region nor the kernel vectors enter either free arena.

The port runs trusted integer code without hardware user/kernel isolation.
FPU context, SMP, Wi-Fi, Bluetooth, PSRAM, and CPU-specific debugger/thread
services are not implemented. `Q$Strap` supports user callbacks for mapped
Xtensa faults. The callback receives the Q9 vector in `a2` and a four-word
resume record on `a1` (saved EPC, raw EXCCAUSE, saved `a1`, saved `a2`). It
resumes by updating the saved EPC, restoring saved `a1` and `a2`, and jumping
to the saved EPC. Other unsupported service slots are disabled in
`Q9E_FilterServices`. `tmode` rejects unsupported page/delete-echo settings
instead of reporting success without changing behavior. Flash layout: ROM loader
at 0x1000 (reserved through 0x10000), RBF volume at 0x10000, Q9Boot extent
at 0x20000; command files use ordinary RBF allocation. Kernel headers map at 0x3f410000.

Regression coverage includes a boot-time kernel call0 argument/return test,
process allocation accounting, Q$Strap fault/resume, crowded module directories,
unsupported tmode options, and `runtimecheck` (64-bit varargs, allocation, CRLF
input and truncating write opens). `runtimecheck` uses the shared test source
`Q9-Tools/ports/common/tests/runtime_check.c`.

`tests/storage_test.py` verifies bootfile lookup/CRC rejection, demand loading,
more than 32 KiB of writes, cold restart, unchanged Q9Boot, execution after
copy/delete/reinstall, malformed relocation rejection without leaks, and missing
or corrupt platform rejection.

For the hardware storage regression, close Serial and run
`Q9E_PORT=/dev/cu.usbserial-0001 python3 kernel/ports/esp32/tests/hardware_storage_test.py`
with pyserial installed. It resets the board and creates/removes named test files.

## Native command image

QXR1 uses the existing 88-byte Xtensa module header. Fields at 0x48, 0x4c and
0x50 contain the little-endian marker 0x31525851, text byte count and relocation
table offset. Text and constants are word-aligned; the table follows constants.
It contains a 32-bit count and sorted `(location, target)` word pairs. Location
is a byte offset in text/constant storage. Target bit 31 selects instruction
RAM; the remaining bits are relative to the selected text or constant base.
The normal padded CRC trailer follows the table. The packer extracts explicit
ELF relocations and rejects unsupported types rather than guessing pointers.

The shared RAM importer lives in `kernel/core/boot_arena.h`. Its host
regression exercises fragmented banks, instruction-only/reclaimable exclusions,
reserved gaps, malformed maps, allocation exhaustion and complete recovery at
16-byte and 4096-byte alignment. Run it with the x86 host test suite; x86,
ARM64 and ESP32 use this importer. The 68k path is unchanged.

## Identity and console

`Q$Sysid` returns `Q9-OS/ESP32` in the identification string. The Q9
processor identifier `0x4C5836` encodes LX6 in ASCII. The module sync
word remains `0x5854`. The bootfile includes the `w` selector. Until a
window driver is loaded, `/w` returns error 221 and `/term` remains the UART.
