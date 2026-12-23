# Q9 ARM64 development system

Q9 runs on QEMU `virt` with an EL1 kernel and independent EL0 command modules.
The default system provides q9sh, timer-preempted processes, native IOMan/SCF,
and disk commands served by the Swift DriveWire RFM server.

For a Pi 400 running 64-bit Linux, [the KVM launcher](pi400/README.md) runs
this system on the Pi CPU with virtual hardware. Native Pi SD boot uses the
same ARM64 kernel module with separate Pi platform and device modules.

## Build and run

From this directory:

```sh
sh build.sh
sh run.sh
```

Requirements: Xcode Clang on macOS (or Clang via `Q9A_CC`), `ld.lld`, LLVM
`llvm-objcopy`, `llvm-readelf`, `llvm-nm`, and `qemu-system-aarch64`.
The normal launcher also requires the sibling DriveWire release server
(`cd ../../../../DriveWire/swift && swift build -c release` from this directory).
The sibling Q9-Tools checkout supplies the canonical system-command sources
and the `ports/common` runtime. Set `Q9_TOOLS_ROOT` to select the checkout.

The kernel is packaged as `build/kernel.mod`; `build/q9arm64.elf` retains its
symbols. `build/q9boot` is a raw stream of complete Q9 modules: kernel first, then
startup modules, using the same format as Pi SD boot. QEMU's `build/q9boot.elf`
contains the small bootstrap and that stream in a separate load segment at
`0x40900000`. The bootstrap copies the raw stream to `0x40300000` and enters
the kernel at offset `0x800`; the kernel validates the stream and places startup
modules on pages in `0x40200000..0x40300000`. The bootstrap does not interpret
module headers. Rebuild the ELF after changing `q9boot`.

This is the default `Q9A_BOOT_SOURCE=memory` path. Set
`Q9A_BOOT_SOURCE=embedded` to exercise the previous embedded-module loader.
The Pi default remains `Q9A_BOOT_SOURCE=sd`, reading the stream from FAT32.
Individual commands are available as `build/modules/*.mod`, with corresponding
ELF files for debugging. Q9 executes the modules, not their ELF intermediates.
The build stages a filesystem at `build/rootfs/DD/CMDS`. Normal `run.sh`
starts DriveWire and installs these commands into `build/rfm-share/DD/CMDS`.
All utility commands live in `CMDS`, outside `q9boot`. The build uses
Q9-Tools `ports/common/commands.json` as its canonical tool manifest; the current
QEMU image installs 52 commands, including native Q9 diagnostics. The bootfile retains
the kernel, startup configuration, drivers, file managers, and `sysgo`. `q9sh` loads from `/DD/CMDS`, so the
QEMU console requires a compatible DriveWire server to reach the shell.
Pi SD boot loads the shell from its FAT32 system disk.

## Shared ARM64 kernel

Pi and QEMU builds produce byte-for-byte identical `kernel.mod` files when
built with the same console/test variant. The image is linked at zero and
runs at any supported page-aligned load address; the loaders currently choose
`0x00200000` for Pi and `0x40300000` for QEMU. Initialized absolute pointers
are relocated into private writable state. The checksummed code/load image
is never patched. Board flags, firmware routines and MMIO constants are not
compiled into the kernel.

The versioned `boot_environment.h` contract supplies usable physical memory,
loader/module/stream bounds, and an opaque firmware context. The Pi loader
parses firmware RAM and excludes reservations; the virt loader reads the RAM
selected with QEMU's `-m` from QEMU's device tree with the same parser. Both
reserve the first 16 MiB, so `-m 128M` leaves 112 MiB to the allocator and
`-m 256M` leaves 240 MiB. See [boot/README.md](boot/README.md) for the virt
layout and the fallback without a device tree.

Each bootfile contains a system module named `platform`. Its implementation
supplies idle, power/reset and optional firmware operations. Init-selected
ticker modules own timer/GIC operations; descriptor-selected drivers own device
I/O. The kernel validates and permanently links the platform module before
initializing IOMan. Early output is a loader callback. The kernel does not
interpret the firmware device tree.

Verification:

```sh
python3 tests/boot/relocation_test.py build/test
python3 tests/boot/kernel_identity_test.py build build/platform-pi
```

The relocation test uses the shared test variant on QEMU `virt` and `raspi4b`,
including CRC and malformed boot-contract rejection. It stops before native
driver startup; this does not replace a physical Pi boot check.

## Shell

```text
help
mdir -e
mfree -e
procs -a
echo hello ARM64
sleep -s 10 &
wait
chd /dd/subdir
chx /dd
pwd
pwd -x
```

Commands include `version`, `mfree` (`mem`), `mdir`, `dir`, `makdir`, `del`, `deldir`, `dump`,
`ident`, `tmode`, `procs`, `uptime`, `date`, `echo`, `sleep`, `reboot`, and `halt`.
`probe`, `fault`, and `spin` provide architecture diagnostics.
The shared `cmds/q9sh` shell implements `help`, `chd`, `chx`, `wait`, `kill`, and `exit`.
Background jobs use `&`; completed children are reaped automatically and the
last 32 statuses remain available through `wait`. Foreground commands wait
for their exact child. Surviving children of an exiting process become parentless
(parent PID 0) and release their process descriptors immediately when they exit.

The shell reads complete commands with I$ReadLn; SCF serializes console reads
and handles editing and echo. Background completion uses F_WAITID signals.

Backspace/Delete edit the input line, Ctrl-C cancels it, and Ctrl-D exits at
an empty prompt. Ctrl-A followed by X exits QEMU. The command limit is 127
characters. Pipes, command lists, environment expansion and shell scripts use
the same implementation as the other ports.

Redirection uses OS-9 syntax:

```text
mdir > modules.txt
echo -z < modules.txt
dump missing >> errors.txt
```

`<` selects stdin, `>` stdout, and `>>` stderr. Output files are created or
truncated. Operators may touch words; filenames may be quoted. Operators
inside quoted arguments remain literal. Built-ins and background children
support redirection, and the shell restores its standard paths before the
next prompt. Duplicate targets or missing filenames are rejected.

Sleep requests follow OS-9 timing: zero is indefinite, one tick yields, and
larger counts wait n-1 interrupts before becoming ready. `sleep -s` uses
1/256-second requests converted by the kernel's 100 Hz clock. Signals can wake sleepers; `kill` sends S_KILL and terminates a process with
status 4. Intercept handlers and timed waits are supported (see ABI.md).

## User debugger

`debug program [arguments]` launches a child stopped at entry. Use `r` for
registers, `l` for instructions, `d`/`e` for memory, `b`/`c` for hardware
breakpoints, `t` to step, `g` to continue, `p` to pause, and `q` to terminate.
A fault stops for inspection rather than terminating the debugged child.
The debugger lives in `/dd/CMDS`, outside `q9boot`, and uses a bounded native
service that permits only its own child. Shared module code is not patched.
This is an initial ARM64 user debugger, without source symbols or kernel debugging.
See Q9-Tools `SYSTEM/debug/README.md` for the full command list and limitations.

## Startup configuration

`build/modules/init.mod` is a non-executable system configuration module.
Its `m_exec` locates the portable OS-9 `init_data` table. The kernel reuses the
portable reader in `../../core/q9k_initmod.c` and validates supported values.
It permanently links init, initializes I/O and starts the configured program.

Edit `init/default.json`, or set `Q9A_INIT_CONFIG` to another JSON file. Missing
fields receive defaults from `init_module.py`; unknown fields fail the build.
The supported defaults include:

```json
{
  "initial_program": "sysgo",
  "parameters": "",
  "system_device": "/dd",
  "console": "/term",
  "ticker": "tkvirt",
  "ioman": "ioman",
  "processes": 16,
  "paths": 64,
  "tick_rate": 100,
  "time_slice": 1,
  "system_priority": 128,
  "min_priority": 0,
  "max_age": 0,
  "compat": 0
}
```

Initial process-table sizes may be 1–65535, system-path limits 3–64, and time slices 1–100
ticks. These values control actual allocation and scheduling. Compatibility
bit 3 disables automatic table expansion, matching this port's fixed bounds.
The tick rate remains fixed at 100 Hz. All three priority/aging fields accept
unsigned 16-bit values; the values above are defaults.
Signal queues support 2–32 entries per process (default 32).
The default RTC is `rtvirt`, using QEMU virt’s PL031 clock. `date`, `date -m`,
and `date -j` show UTC through the shared Q9-Tools command. Init `rtc` may be
empty for systems without an RTC; compat bit 2 (value 4) skips automatic clock loading.
Events, accounting, extension lists and custom memory/cache lists remain
unsupported; requesting them fails validation. The old custom
`boot_parameters` field is no longer accepted. See [ABI.md](ABI.md) for offsets,
limits and the distinction between portable configuration and this port's ABI.

`ident -m init` shows the table offset and integrity checks; `dump -m init`
dumps the module. The module uses the portable 88-byte header and complemented
CRC-24 trailer, with ARM sync 0xff79. See [MODULE_FORMAT.md](MODULE_FORMAT.md).

## Host files through DriveWire

From the repository root:

```sh
sh kernel/ports/arm64/run_rfm.sh
```

The launcher starts the release Swift DriveWire server, supplies a dedicated
virtio-console connection, and stops its owned server when QEMU exits. Default
host files live under `build/rfm-share/DD`. The launcher creates `DD/CMDS`
and refreshes the managed command files plus `DD/init.mod`, preserving
unrelated files. Pass a share directory as the first argument, or override `Q9A_DRIVEWIRE_SERVER` and
`Q9A_DRIVEWIRE_PORT`. Rebuild the sibling server with `swift build -c release`
from `DriveWire/swift` when updating guest protocol support.

`dir`, `dump`, `ident`, and `del` use native IOMan file services. `chd` and `chx`
select independently inherited data and execution directories. Device names
are case-insensitive; filename case is preserved. RFM files support create,
read, write, seek, metadata, delete and directory creation; directory data
access remains read-only.

Mode zero allows metadata queries but denies data I/O. Mode 0x40 requests
exclusive access, retained until the final inherited or duplicated reference
closes. Execute access (0x04), including tools using `-x`, checks host execute
permission. Read/write permissions use the server account's host permissions;
OS-9 user/group identities are not emulated. Create truncates by default;
exclusive creation and append modes are also supported. Delete refuses files
with live RFM paths, including hard-link aliases.

Native reads distinguish EOF from read errors. Existing RFM read operations
return status, count and payload; existing write operations return a completion
status, and Q9 propagates host write errors. `del -f` and `del -e` are accepted
by the shared command but do not implement forced deletion or secure erasure.
See [RFM](../../../manager/rfm/README.md) and
[IOMan](../../../ioman/native/README.md) for details.

## Architecture and limits

`tkvirt` owns the QEMU timer and GICv2. The kernel schedules processes after the
configured time slice. Kernel services mask IRQs while executing. RFM yields
when waiting for the host, allowing the scheduler to run other processes. Ready tasks are selected by priority-based aging; initial
priority defaults to 128, and init/fork may select another priority. Minimum
priority gates both execution and aging. A nonzero maximum age caps low-priority
aging and gives higher priorities strict precedence. Runtime GetSys/SetSys
access is available for these two policy fields; see ABI.md.

EL0 privilege separation is active. Pi 400 SD builds enable the identity MMU and CPU caches by default.
Set `Q9A_MMU=off` for uncached operation. QEMU and embedded Pi builds
keep the MMU off by default. System-call buffers are
checked against shared code (read only), private data, and stack; processes share an address space even in identity mode. Code/constants are shared; each process has initialized private data,
BSS and a stack, freed at exit. Its descriptor/status reserve the PID until
collected, after which the PID is reused. Disk-backed program/data loading is supported through IOMan/RFM.
General mounting remains future work. Signal intercept nesting is bounded to four contexts. Existing ARM32, x86 and 68k binaries cannot execute
as AArch64 programs. Native initialized pointer relocations are supported; GOT and unsupported
instruction/relocation forms are rejected.

The kernel reuses the portable allocator, module validation, directory, string
and init-reader code in `../../core`. Device descriptors select
separate IOMan, file-manager and driver modules; mutable state is kernel-owned.
The initial standard paths are opened using the configured console descriptor.
The default disk alias `/dd` resolves to the physical device selected in Init.
The Pi 400 uses `/sd0`. On virt, `/dw0` attaches RFM and DWIO on first use.
Both spellings access the same volume. The host share remains `/DD`.

## Verification

From the repository root:

```sh
python3 kernel/ports/arm64/tests/boot_validation_test.py
python3 kernel/ports/arm64/tests/console_test.py
python3 kernel/ports/arm64/tests/descriptor_test.py
python3 kernel/ports/arm64/tests/rfm_test.py
python3 kernel/ports/arm64/tests/sleep_test.py
python3 kernel/ports/arm64/tests/process_data_test.py
```

Tests cover malformed boot modules and configuration fields, relocated init
tables, expandable process indexes, configured path limits and time slices, shell redirection,
file operations, exclusive opens and permission checks, EOF/errors, process
cleanup, preemption, register preservation, sleep units, and reboot. RFM tests
require the Swift server. Each suite writes logs below its own build directory.

## Fork startup ABI

Execution ABI 0xa647 uses a structured fork request and native startup record.
Fork supports priority (zero inherits), 0–32 inherited path slots, additional
working-stack memory and an explicit 0–4096-byte parameter payload. Embedded
NULs are retained. The C entry adapter supplies parameter bytes as its first
argument and a `q9a_fork_params` pointer as its second. `procs` shows priority.
The shell inherits only standard paths 0–2; working directories are also copied.
See [ABI.md](ABI.md) for layouts, memory accounting and supported limits.

Rebuild all guest modules with this ABI; old 0xa641/0xa643 boot bundles are rejected.
Code/constants now stay in one resident module. Each fork receives zeroed BSS,
copied initialized data and native 64-bit code/data pointer relocation through
`m_idata`/`m_idref`. The compiler reserves x28 as the private-data base; the
packager transforms data references before sealing the shared module. Data
and stacks are separate allocations.

The `probe` diagnostic verifies shared code identity, unchanged module bytes,
independent initialized globals and BSS, relocated function/data/interior
pointers, and PID reservation/reuse around zombie collection. The process-data
host suite also checks malformed relocation lists and 64-bit addresses.

The default initial process is `sysgo`. It prints the Q9 ARM64 banner, selects
`CMDS` beneath the configured system device as the execution directory (normally
`/dd/CMDS`), and starts `q9sh` with standard paths 0–2, waits for it, and restarts it after shell exit.
Set `initial_program` to `q9sh` to boot directly into a shell.


Additional commands can be placed in the execution directory as standalone
current-ABI `.mod` images (the filename need not have an extension). `q9sh`
loads missing commands automatically through Q$Fork. Startup already selects
`/dd/CMDS`; `chx` can change that selection. The separate Q9-Tools `load`
command keeps a module resident until `unlink name`; running children retain their own links. Concatenated module
groups unload together when all members are unlinked. Files are limited to
2 MiB; disk-loaded system modules and revision replacement
remain unsupported. See ABI.md for group-reuse limits and the native execution
prefix. Run `python3 tests/module_loading_test.py` for real DriveWire coverage.


The default boot image excludes all utility commands. They are stored as
extensionless executable module files in `/dd/CMDS` and loaded on demand.
The availability report is `build/rootfs/arm64-tools.json`; missing kernel
services and architecture-specific tools are listed explicitly and are not
installed as placeholders. Use `dir /dd/CMDS` to list installed commands.
The bootfile retains `sysgo` and `q9sh` as startup processes, along with the
kernel, platform, configuration, managers and drivers. If CMDS cannot be
selected, sysgo reports it and still starts the resident shell.

`Q9A_RESIDENT_COMMANDS=all sh build.sh` builds the explicit all-resident test
profile; the normal default is `core`. Isolated console and attachment tests
select `all`; `tests/module_loading_test.py` exercises the default disk profile,
provisioning, startup directory selection, shell restart and disk command
lifetime through real DriveWire.


`load` is compiled from the shared Q9-Tools `SYSTEM/load/load.c` and installed
as `/dd/CMDS/load`. It is forked like any other disk command; q9sh has no load
built-in. The command supports multiple files, quoted names, `-?`, `-l`, `-i`,
`-d`, `-d=path`, `-z`, `-z=file` and `-s`. Memory colors are rejected
on this port. Sticky modules stay resident at zero links; an additional `unlink`
releases them. Idle disk groups may be reclaimed under memory/directory pressure. Loaded modules remain resident after the utility and shell exit
until explicitly unlinked. `load` itself unloads after its normal command exit.


`link` and `unlink` also build from their shared Q9-Tools `SYSTEM/` sources and
run as `/dd/CMDS/link` and `/dd/CMDS/unlink`; the shell has no module-management
built-ins. `link name` adds one explicit resident reference, and `unlink name`
releases one. They support multiple names, `-?`, `-z` and `-z=file`. References
survive utility/shell exit; running processes keep their own references.
`unlink -f` is not supported. The integration test verifies link counts, list
input, protected references, missing command files and utility self-unloading.


Errors use OS-9000 grouped decimal notation: `000:216` is group zero, error
216; `007:001` is group seven, error one. The native error value remains
32 bits (group in the upper 16 bits). DriveWire status bytes remain group zero.

An explicit `unlink` can unregister an idle boot program, including `halt`.
Busy programs and pinned system modules report `000:209`; absent names report
`000:221`. Boot-image storage remains reserved, while disk-loaded groups return
their allocation after their last reference is released. Reload the program
from a module file or reboot to restore an unregistered boot command.

See [PARITY.md](PARITY.md) for the OS-9/ARM compatibility worklist.


Native process control now includes Q$ID, Q$SPrior, Q$SUser and Q$Chain.
Programs can query live identity, change priority, change ownership under
OS-9 rules, and replace their primary program while preserving PID, family
relationships, directories and selected paths. Chain failures become exit
statuses for the parent; chain never returns. Group-zero users have superuser
privileges. The real DriveWire module-loading suite also verifies these
services, including disk self-chain and chain with a full process table.


Q$SRqMem and Q$SRtMem provide tracked user memory, including largest-block
requests. Grants round to 16 bytes and are usable as syscall buffers. Blocks
are private to the allocating process, reclaimed on exit/chain and included
in process memory reports. The current limit is 64 blocks per process; color
zero selects the single arena. See ABI.md for errors and ownership rules.


Q$SSpd and Q$AProc suspend and reactivate processes. Suspension retains their
resources; activation or signals allow them to continue. Pending reads and
waits are canceled rather than left attached to inactive processes. `procs`
marks suspended processes with `h`. Run `python3 tests/scheduler_policy_test.py`
for exact policy boundaries; the signal suite exercises the live services.


`makdir` is built from Q9-Tools and installed in /dd/CMDS. It supports -p for
parents, -x for the execution directory and -z/-z=file for lists. Native Create
accepts permission fields and initial size (mode 0x2000); SS.Attr/SS.Size update
existing paths. RFM maps permissions to POSIX host bits and uses the server's
account. Rebuild all guest modules for ABI 0xa647 and update DriveWire together.


`del` now refuses directory targets. `deldir` prompts with Delete, List, or
Quit before recursively removing a directory's contents and then the directory.
It supports -x and stdin/file lists. Quit/EOF preserve remaining roots; errors
stop traversal. Device roots and directory symlinks are refused. Legacy name
fields and a 24-level traversal bound impose limits described in ABI.md.

### Process storage and scheduling

`processes` in init selects the initial PID-table size, rather than a hard
process limit. Descriptors and IOMan per-process path records are allocated from
the system arena. Both PID indexes expand as needed; collected PIDs are reused.
Compat bit 3 (`B_EXPTBL`, value 8) preserves fixed process/module table sizes.
The default compatibility value is now zero, enabling expansion.

The scheduler uses age-ordered ready queues and deadline-ordered sleep/wait
queues instead of scanning every process slot on each tick. Pending reads and
zombies have their own queues. The kernel's process types, storage, lifecycle,
signals and scheduler are separated into `process*.h`; IOMan's per-process path
ownership is in `ioman/native/process_paths.h`.

Run `python3 tests/process_queue_test.py` for randomized queue invariants with
ASan/UBSan. Console tests exercise more than 16 concurrent processes, repeated
cleanup and reuse; boot validation checks both expandable and fixed tables.
The 16 MiB arena and 64 system paths remain limits; module slots expand.

Modules marked sticky in their headers, or loaded with `load -s`, remain resident
after their last active reference is released. `mdir` displays logical signed
link counts, including -1 for released members of groups that remain resident.
Init compat bit 0 ignores sticky retention. See ABI.md for grouped lifetime,
permissions, reclaim and the effective directory attribute used by `load -s`.

The module directory starts at 64 slots and expands with available arena memory.
Per-process explicit module links are sparse resource records. Directory growth
preserves primary pointers, retained references, sticky state and loaded groups.
ARM64 `mdir` streams its listing without a 256-entry limit. Data modules are packed
on 16-byte boundaries; executable modules keep page alignment. Run
`python3 tests/module_table_test.py` and `python3 tests/module_loading_test.py`
for relocation, allocation rollback and more-than-400-module coverage.

Remote WRITE/WRITLN now batches the unchanged header and payload into one virtio
submission. This halves TX notifications/completion waits per write and supports
the full 4096-byte payload limit. RX copies contiguous spans. Driver-owned TX
buffers remain valid after timeout. Completion interrupts resume a private RFM
worker; queued callers sleep while other processes run. Disk module loading
preserves its progress across these waits. See
`tests/dwio_test.py`, `tests/rfm_wire_test.py` and `tests/rfm_test.py` for counters,
failure handling and end-to-end binary transfer checks.
`tests/async_io_test.py` checks delayed replies, CPU and console progress, FIFO
ordering, cancellation and transaction deadlines.

Disk module loading sizes candidate metadata to the modules present in the file.
A single-module load keeps its candidate on the stack, avoiding a temporary
table that previously grew with file size. A maximum-size single-module load
saves 182,336 arena bytes. Validation and atomic bundle rollback remain in place. `tests/module_candidates_test.py` covers sizing
and malformed tails; `tests/module_loading_test.py` includes a 2 MiB program and a 256 KiB memory-pressure case.

The reader now uses page-aligned input storage, returning alignment slack before
reading the file. Single modules and compatible new-module bundles retain this
buffer directly after validation. Other layouts keep the copy path. A 256 KiB
module can load with 320 KiB free; it retains only 256 KiB plus link bookkeeping.
`tests/module_storage_test.py` verifies alignment and low-memory fallback.

Arena profiling: run `python3 tests/arena_profile.py` from this directory. It
instruments a generated host copy of the shared allocator, with no kernel
counters or logging. The deterministic simulation uses 128 process slots,
40,000 replacement/exit cycles, and five allocations per live slot: 2 KiB of
process bookkeeping, 1 KiB of path storage, a 16 KiB stack, a 96-byte I/O job,
and a 4–32 KiB module image. These are modeled sizes, not a captured guest trace.
It checks free-list ordering/accounting throughout and complete coalescing at
shutdown under ASan/UBSan.

The baseline makes 150,000 allocations and visits 9,040,552 free blocks (60.27
per allocation); frees traverse 6,499,987 links. Fragment count peaks at 92.
The final live snapshot has 29,565,760 free bytes, with 29,209,056 in its largest
block: 1.21% lies outside that block. Full cleanup restores one free region.

Two temporary cache experiments preserved allocation addresses and fragmentation
but provided little benefit: caching the highest block reduced allocation
inspections to 8,947,453 (1.03%); caching the last fitting block reduced them to
9,035,169 (0.06%). Cache checks count as inspections in these comparisons.
Neither experiment is retained. These counts do not establish wall-clock
speedups. A different workload or a size/address index needs measurement before
changing the allocator's highest-fitting-block policy or block metadata.

Scheduler profiling: `python3 tests/scheduler_profile.py` compares the actual
queue code with baseline commit `0a9d505` (which must exist in local Git history).
Generated host copies count node visits for 2,000 selections at 16, 64, 256 and
1,024 runnable processes. Uniform/mixed priorities, minimum/capped aging and
16-bit saturation must produce identical selection and queue-age traces.
ASan/UBSan and queue-order/link invariants run throughout. This is a host
simulation, not a measurement of guest CPU time.

Ready insertion now checks whether a task belongs at the tail before scanning.
Ties still append in FIFO order. With default minimum=maximum=0, uniform
saturating aging preserves queue order, so make_ready skips the reorder pass.
At 1,024 equal-priority runnable tasks, maintenance node visits fall from
6,138,000 to 2,048,000 (66.6%); the mixed-priority case falls from 6,103,589 to
2,240,695 (63.3%). Configured minimum/capped policies retain the reorder pass.
The capped test pays one extra tail inspection per insertion (4,122,000 to
4,124,000 visits at 1,024 tasks). Aging and higher-priority checks remain linear;
these counts do not establish a corresponding wall-clock speedup.

The runtime implementation is organized by responsibility. `runtime.c` owns
shared runtime state, low-level validation and fault diagnostics;
`runtime_devices.h` handles IOMan/ticker module attachment; `runtime_clock.h`
handles RTC/wall-clock services; `syscall_dispatch.h` handles EL0 exceptions
and native service dispatch; and `runtime_boot.h` validates the boot directory
and starts the initial process. Module loading/lifecycle and process queues,
signals and scheduling remain in their existing focused implementation headers.
These private headers form one translation unit, preserving static linkage and
compiler optimization across the runtime. A before/after build of this source
split produced identical bytes for all 37 packaged kernel/system/program images.

The service bodies under `syscalls/` are private `.inc` case fragments for the
switch in `syscall_dispatch.h`: `io.inc` handles IOMan/legacy console calls;
`memory.inc` handles private allocations; `process.inc` handles identity,
ownership, priorities, Fork and Chain; `modules.inc` handles module references;
`signals.inc` handles intercepts, waits, signals and process exit; and
`reports.inc` handles memory/module/process snapshots. Exception accounting,
retry/completion handling and final scheduling stay centralized in the
129-line dispatcher, along with the short system-control services. The fragments
share its local context and preserve case order, avoiding extra dispatch layers.
A before/after build produces identical bytes for all 37 packaged modules.

Native module readers share unaligned little-endian field helpers in
`module_bytes.h`. The boot loader, header integrity checks, private-data fixups,
descriptor parsers and disk loader use those readers. `module_native.h` supplies
the program execution-prefix check used by boot/disk loading and the complete
instruction-range check used by kernel/IOMan module callbacks. Header/CRC
validation and role-specific type, permission and relocation policy stay with
their callers. Callback checks exclude the header and CRC, including partial
instructions at the end of malformed input.

Repeated attachment callback checks stay in one out-of-line function per module.
With the current build this reduces packaged IOMan from 20,144 to 19,536 bytes
(608 bytes, 3.0%); packaged kernel size remains 49,760 bytes. These checks run
during attachment rather than on each ordinary I/O operation. Native boundary
checks run under ASan/UBSan in `tests/module_native_test.py`; boot rejection,
descriptor and real-server module-loading tests cover their callers.

The [OS-9 ARM reference comparison](docs/OS9_ARM_REFERENCE.md) records observed
init and console/disk descriptor differences from an OS-9/ARMv7 V6.2 image,
including the pre-I/O pointer alignment finding and the ARM32/LP64 distinction.
It separates verified bytes from inferred field meanings and proposes the next
compatibility work. Proprietary reference images remain outside this repository.

## Direct host filesystem

The DHF manager and driver port the existing 68k DHF command interface to the
ARM64 IOMan. With the Q9 QEMU DHF device, `/dd` can use a host directory.
Build with `Q9A_DHF=1` to select the DHF descriptor. `Q9A_DD_CONFIG` can
override its path. The QEMU overlay, launcher and instructions are in the sibling
`Q9-Flux/Q9-Flux-PI400` component. `tests/dhf_test.py` builds and exercises Q9
against that device, including host reads, writes, permissions and read-only mode.

Further remote drives are listed in `Q9A_EXTRA_DEVICES` (descriptor files separated
like PATH). IOMan attaches up to four drives. `driver/remote/dhf/desc/h1.json` is a
second name for the `/dd` DHF device. `driver/remote/dwio/desc/h0.json` is an RFM drive
over DriveWire; it needs a DriveWire server and the virtio console, for example
`flux-q9-arm64 --drivewire 65504` in Q9-Flux-PI400:

```sh
Q9A_MMU=identity Q9A_DHF=1 Q9A_DD_CONFIG=driver/remote/dhf/desc/dd.json \
Q9A_EXTRA_DEVICES=driver/remote/dhf/desc/h1.json:driver/remote/dwio/desc/h0.json \
sh kernel/ports/arm64/build.sh kernel/ports/arm64/build/dhf
```

### Native Pi 400 RAM updates

The native build includes a resident `update` command and packages
`q9pi400.q9u` alongside `q9pi400.img`. Install the receiver once using the
normal Linux tryboot procedure. For subsequent development updates, run
`update` at the Q9 prompt, then on the Mac:

```sh
python3 kernel/ports/arm64/pi400/native/update_tool.py send \
  kernel/ports/arm64/build/modular/q9pi400.q9u
```

The sender selects only the Q9 USB CDC VID/PID (`cafe:4009`). An explicit
`--port /dev/cu.usbmodem...` may be used for a verified Q9 device. No third-party
Python packages are required. The receiver waits 60 seconds; Escape cancels.
A stalled transfer times out after 10 seconds per 4 KiB block. Transfers are
acknowledged, and the receiver requires a final `BOOT` message after validation.
An invalid header, checksum, target, size, entry instruction, or incomplete
transfer leaves the current image running. CRC32 detects transfer corruption;
it is not image authentication. Only transfer trusted builds.

The format is a 32-byte little-endian header (`<8s6I`): magic `Q9PIUPD1`,
version 1, board 400, image size, CRC32, load address `0x80000`, entry address
`0x80000`, followed by the raw standalone image (maximum 1 MiB).
The receiver checks the firmware memory map before using reserved staging RAM
at `0x800000`, a preserved device tree at `0xe00000`, and a position-independent
handoff stub at `0xf00000`. All lie in the low 16 MiB already excluded from the
allocator. Before overwriting boot RAM, it halts xHCI DMA, disconnects USB CDC,
disables timer interrupts, and enters the new loader at EL1 with the device tree
in x0. In the Pi identity profile the uncached handoff code drains the
Cortex-A72 caches and disables translation before entering the new image.
See [Pi memory profiles and benchmarking](pi400/native/CACHES.md).

RAM updates do not change the SD card. A power cycle returns to the normal SD
boot configuration. The warm USB restart path has been exercised on a Pi 400.
The handoff itself is covered by
`tests/usb/update_jump_test.py` on QEMU's Pi 4 model. Format and sender tests are
in `tests/usb/update_format_test.c` and `tests/usb/update_tool_test.py`.

Native startup is quiet by default. Build with `Q9A_PI_DEBUG=1` to include
PCIe/USB register diagnostics, enumeration status, framebuffer mode, and the
firmware RAM summary. Initialization failures remain visible in normal builds.


### Pi hardware driver modules

The native kernel no longer links the display renderer, USB host controller,
keyboard HID stack, or TinyUSB device stack. Boot-resident OS-9 driver modules
provide that hardware support:

| Module | Source | Responsibility |
| --- | --- | --- |
| `vidpi` | `driver/video/bcm` | HDMI framebuffer, circular scrolling, visible underline cursor |
| `usbhost` | `driver/usb/pi400`, `driver/usb/host`, `driver/usb/xhci` | PCIe/VL805, USB bus enumeration, HID keyboard input |
| `usbdev` | `driver/usb/bcm/device.c`, pinned TinyUSB | USB CDC connection to the Mac, including update transport |
| `scpicns` | `driver/scf/scpicns` | SCF console binding the display, keyboard, and maintenance transport |

The Pi starts one full-screen 80×24 HDMI shell on `/term` (also `/w1`).
The startup script opens USB serial `/t0` for updates. Run `wgrid` to show
[four text windows](pi400/native/WINDOWS.md). Start additional shells
on demand with commands such as `q9sh <>>>/w2 &`.

The loader retains its early framebuffer console for boot failures. The kernel
keeps memory discovery, firmware mailbox access, reboot/update policy and small
driver-instance adapters. Hardware code resides in separately sealed `.mod`
files and appears in the module directory.

The shared USB code of `usbhost` is tested without the Pi:

```sh
python3 driver/usb/tests/usb_host_test.py   # bus, HID keyboard, console binding, xHCI failure paths (ASan/UBSan)
python3 driver/usb/tests/usb_xhci_test.py   # against QEMU's emulated xHCI, direct and behind a USB2 hub
```

`include/q9driver.h` defines the versioned EL1 driver ABI. Each hardware driver has
immutable shared code and private, page-aligned data initialized from validated
OS-9 idata/idref tables. The entry gate in `drivers/entry.S` installs the instance
in x28 and restores the caller's x28 on return; nested cross-driver calls use the
same gate. Drivers receive explicit firmware and diagnostic services rather than
referencing kernel symbols. `usbhost` private storage, including its DMA pool,
must fit the supported first-GiB DMA window. The display verifies its framebuffer
lies within firmware's GPU reservation before using it.

The kernel validates and links each module before attachment. Instances and
module references are retained for the device lifetime; live hot-unload is not
exposed. General user `load` still cannot introduce privileged driver code.
The ARM64 instance test (`tests/drivers/instance_test.py`) checks relocation,
isolated state, nested calls, context preservation and immutable code. The
framebuffer test covers cursor positioning/restoration and scrolling fallback.


The native driver build uses `-fno-strict-aliasing`, as required by TinyUSB's
OSAL event queue. Its event copies use `intptr_t` aliases; compiling without that
flag can cause a correctly received SET_ADDRESS request to be processed as zero
at `-O2`. `tests/usb/device_queue_test.c` covers that failure with the actual
TinyUSB queue implementation (compile with the native TinyUSB includes and the
same aliasing flag).
## Pi 400 SD and FAT32

The native Pi image includes `sdpi`, a separate driver module with private
state. `sdinfo` initializes the BCM2711 EMMC2 controller on demand, identifies
an SDHC/SDXC card, reads sector zero twice, compares the results, and reads
the boot sector of each in-bounds primary MBR partition. It reports card size,
clock, partition locations, and FAT boot-sector hints. The command requests
a bounded block report through GetStat on `/dd` and writes it to path 1.
This requires a mounted volume. The report follows the shell cursor and can
be redirected or piped (for example, `sdinfo | wc`).

The SD transport uses single-sector 512-byte PIO reads and writes, one-bit
signaling at up to 25 MHz, and no DMA. `sdinfo` itself remains read-only.
`fatfm` is an independent file-manager module with private state. IOMan attaches
it to `/dd` using `pi400/native/dd.json`, which selects primary MBR partition 1.
It supports open/create/read/write/readln/writeln/seek/close, directory enumeration,
mkdir/delete, chdir, size/position/descriptor queries, and truncation/extension.
File loading uses the existing kernel loader through these normal I/O services.

The block device is initialized on the first `sdinfo` or `/dd` operation. Normal
boot stays quiet. The file manager verifies the partition and FAT32 volume, bounds
all filesystem I/O to that partition, and synchronizes file data and metadata after
writes. The MBR and other partitions are never exposed to FatFs for writing.

See [the file-manager notes](../../../manager/fatfm/README.md) for configuration,
filename/attribute limits and tests. The host image tests and packaged ARM64
IOMan integration test pass. Native SD initialization has been confirmed on the
Pi 400; FAT32 directory/file hardware verification is still pending.
Standard-capacity SDSC, SDUC, GPT, extended partitions, exFAT, filesystem formatting,
and persistent boot-image installation are not supported by this implementation.

An absent or unsupported card does not prevent booting the shell or running the
USB updater. Controller failures have deadlines and retain diagnostic state.
After a filesystem I/O error, that mount rejects further operations until reboot,
preventing retries from writing through stale cached metadata.

Hardware references:

- [Raspberry Pi BCM2711 device tree](https://github.com/raspberrypi/linux/blob/rpi-6.18.y/arch/arm/boot/dts/broadcom/bcm2711.dtsi)
- [Pi 400 firmware GPIO assignments](https://github.com/raspberrypi/linux/blob/rpi-6.18.y/arch/arm/boot/dts/broadcom/bcm2711-rpi-400.dts)
- [Firmware power and clock mailbox interface](https://github.com/raspberrypi/firmware/wiki/Mailbox-property-interface)

Run the host model with sanitizers:

```sh
SDKROOT=$(xcrun --sdk macosx --show-sdk-path) /usr/bin/clang \
  -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=address,undefined \
  driver/block/sd/tests/sdhost_test.c driver/block/sd/common/sdhost.c \
  -o /private/tmp/q9-sdhost-test
/private/tmp/q9-sdhost-test
```

## December 2026 upstream integration

`work/pi400-upstream` consolidates the native Pi work on upstream main at
`89e9a37`, including #70–#74. Q9-Tools uses `work/pi400-tools-upstream`, rebased
on its main at `7c9a6a2`. The original development branches are preserved.
The shared kernel retains loader-supplied memory ranges (112 MiB usable with
the standard 128 MiB QEMU setup), 16 MiB module data, 2 MiB module files,
FP/SIMD context switching, DHF and four remote drives. Debugger status exports
only the general-register prefix of the larger saved frame.

The debugger test includes SIMD constant and private-data loads (relocation 299)
and checks their state across breakpoints, single stepping and a blocking SVC.
`tests/dhf_test.py` additionally exercises simultaneous DHF `/dd`, alias `/h1`
and DriveWire `/h0`, including copying a file between transports. Set
`Q9A_DHF_QEMU` to a DHF-enabled QEMU executable to run it.

The upstream mixed QCC/Clang test reproduces its pre-LP64 baseline of 5/38
passing cases on this kernel. All eight native compiler tools build and install,
but a native hello-world compile faults in `qcir`; the same image and input fault
on untouched upstream Q9-OS main. This remains a compiler integration issue to
coordinate with the QCC maintainers. It is not a passing native compiler smoke test.

The initial integration at 8bd28c6 kept module-link exit semantics unchanged. Kernel accounting
and loader changes remain coordinated with the library and `qlarm64` work;
the LP64/AAPCS64 compiler changes stay on the compiler team's feature branch.

### OS-9 explicit module-link lifetime

Explicit Q$Link/Q$Load references now survive process exit, faults, kills and
Chain. Only the primary reference is released automatically. Another process
with module read access can explicitly release a reference by address or name;
primary and kernel/device references remain protected. The tools no longer use
KEEP flags. Legacy KEEP bits remain accepted as no-ops for existing binaries.
The loader suite checks persistence, cross-process unlink, non-root access,
permission denial and directory growth while references survive.

### Pipes

The ARM64/Pi bootfile now includes the separate PIPEMAN file manager and `/pipe`
descriptor. Use `echo hello ! grep hello` (or `|`) for concurrent shell pipelines;
up to eight external-command stages are supported. Named pipes use `/pipe/name`,
and `dir /pipe` lists them. `count` reads stdin when no filename is supplied.
See [PIPEMAN](../../../manager/pipe/README.md) for lifetime, status calls and tests.

### Measuring startup

Set `Q9_BOOT_TIMING=1` at build time for a diagnostic image. Normal images
omit the trace. The SD and memory loaders and the kernel print hardware
counter timestamps in milliseconds. Subtract adjacent values to measure
each interval. On the Pi 400 SD build, the first mark is sampled in the
assembly entry point, after firmware has handed control to Q9. The loader
buffers timestamps until it is ready to branch, then prints them on HDMI.
The interval includes video setup, driver start, FAT mount, file read,
validation, copying and memory-map setup. Card initialization can occur
during mount. If the backup slot is used, the read interval includes the
failed first attempt. The final loader mark excludes printing the report
and the branch itself. The memory loader prints as it goes, starting at
loader readiness. Kernel marks also include preceding output overhead.

SysGo uses the runtime's separate 100 Hz tick count. It samples entry,
the point just before printing the banner after opening the console,
completion of directory setup, and return from the startup procedure.
It prints these values together after startup. On a Pi 400 with a USB
shell, add `Q9_BOOT_TIMING_PORT=t0` to send this line to /t0 instead.
This lets a diagnostic SysGo measure console startup with a stock loader
and kernel. The early marks require rebuilding their respective components.

Run the focused QEMU checks from the repository root.

```sh
python3 kernel/ports/arm64/tests/sysgo_test.py --boot-only
Q9_BOOT_TIMING=1 python3 kernel/ports/arm64/tests/sysgo_test.py --boot-only
```

For an idle Pi 400 with Wi-Fi autostart and a USB shell, run
`python3 kernel/ports/arm64/tests/usb/responsiveness_test.py PORT --reboot`.
This reboots the board and measures USB enumeration and shell responses.
USB enumeration and HDMI sign-on are separate events.
Add `--background-wifi` for a startup script ending in `wifijoin auto &`.
The test checks for a waiting shell under SysGo while the detached join
is still running, then verifies gateway connectivity.
