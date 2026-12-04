# Q9 ARM64 development system

Q9 runs on QEMU `virt` with an EL1 kernel and independent EL0 command modules.
The default system provides q9sh, timer-preempted processes, native IOMan/SCF,
and disk commands served by the Swift DriveWire RFM server.

For a Pi 400 running 64-bit Linux, [the KVM launcher](pi400/README.md) runs
this system on the Pi CPU with virtual hardware. Standalone Pi boot remains
separate work; the Linux host supplies its display, keyboard and USB support.

## Build and run

From this directory:

```sh
sh build.sh
sh run.sh
```

Requirements: Xcode Clang on macOS (or Clang via `Q9A_CC`), `ld.lld`, LLVM
`llvm-objcopy`, `llvm-readelf`, `llvm-nm`, and `qemu-system-aarch64`.
The normal launcher also requires the sibling DriveWire release server
(`cd ../../../DriveWire/swift && swift build -c release` from this directory).
The sibling Q9-Tools checkout supplies the canonical system-command sources
and `ports/arm64` runtime; override its location with `Q9_TOOLS_ROOT`.

The kernel is packaged as `build/kernel.mod`; `build/q9arm64.elf` retains its
symbols. The boot loader and resident modules are bundled as `build/q9boot.elf`.
Individual commands are available as `build/modules/*.mod`, with corresponding
ELF files for debugging. Q9 executes the modules, not their ELF intermediates.
The build stages a filesystem at `build/rootfs/DD/CMDS`. Normal `run.sh`
starts DriveWire and installs these commands into `build/rfm-share/DD/CMDS`.
A standalone QEMU boot without that filesystem has only the resident tools.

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
The shell implements `help`, `chd`, `chx`, `wait`, `kill`, and `exit`.
Background jobs use `&`; completed children are reaped automatically and the
last 32 statuses remain available through `wait`. Foreground commands wait
for their exact child. Surviving children of an exiting process become parentless
(parent PID 0) and release their process descriptors immediately when they exit.

The shell reads complete commands with I$ReadLn; SCF serializes console reads
and handles editing and echo. Background completion uses F_WAITID signals.

Backspace/Delete edit the input line, Ctrl-C cancels it, and Ctrl-D exits at
an empty prompt. Ctrl-A followed by X exits QEMU. The command limit is 127
characters. Pipes, command lists, environment expansion and shell scripts are
not implemented in this bootstrap shell.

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

## Startup configuration

`build/modules/init.mod` is a non-executable system configuration module.
Its `m_exec` locates the portable OS-9 `init_data` table. The kernel reuses the
portable reader in `kernel_x86/q9x86_initmod.c` and validates supported values.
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
sh kernel/kernel_arm64/run_rfm.sh
```

The launcher starts the release Swift DriveWire server, supplies a dedicated
virtio-console connection, and stops its owned server when QEMU exits. Default
host files live under `build/rfm-share/DD`. The launcher creates `DD/CMDS`
and refreshes the fifteen managed command files plus `DD/init.mod`, preserving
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
See [RFM](../../fileman/rfm/README.md) and
[IOMan](../../ioman/ioman_arm64/README.md) for details.

## Architecture and limits

`tkvirt` owns the QEMU timer and GICv2. The kernel schedules processes after the
configured time slice. Kernel services mask IRQs while executing. RFM yields
when waiting for the host, allowing the scheduler to run other processes. Ready tasks are selected by priority-based aging; initial
priority defaults to 128, and init/fork may select another priority. Minimum
priority gates both execution and aging. A nonzero maximum age caps low-priority
aging and gives higher priorities strict precedence. Runtime GetSys/SetSys
access is available for these two policy fields; see ABI.md.

EL0 privilege separation is active, but the MMU is off. System-call buffers are
checked against shared code (read only), private data, and stack; hardware memory isolation is not
available. Code/constants are shared; each process has initialized private data,
BSS and a stack, freed at exit. Its descriptor/status reserve the PID until
collected, after which the PID is reused. Disk-backed program/data loading is supported through IOMan/RFM.
General mounting remains future work. Signal intercept nesting is bounded to four contexts. Existing ARM32, x86 and 68k binaries cannot execute
as AArch64 programs. Native initialized pointer relocations are supported; GOT and unsupported
instruction/relocation forms are rejected.

The kernel reuses portable allocator, module validation, directory, string and
init-reader code currently located in `kernel_x86`. Device descriptors select
separate IOMan, file-manager and driver modules; mutable state is kernel-owned.
The initial standard paths are opened using the configured console descriptor.
The `dd` descriptor lazily attaches RFM and DWIO on first use.

## Verification

From the repository root:

```sh
python3 kernel/kernel_arm64/tests/boot_validation_test.py
python3 kernel/kernel_arm64/tests/console_test.py
python3 kernel/kernel_arm64/tests/descriptor_test.py
python3 kernel/kernel_arm64/tests/rfm_test.py
python3 kernel/kernel_arm64/tests/sleep_test.py
python3 kernel/kernel_arm64/tests/process_data_test.py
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
and stacks are separate allocations. The MMU remains off.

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


The default boot image excludes these disk commands: `version`, `uptime`,
`echo`, `sleep`, `dir`, `pwd`, `dump`, `ident`, `tmode`, `del`, `load`, `link`, `unlink`, `makdir` and `deldir`. They are stored
as extensionless executable module files in `/dd/CMDS`, loaded on demand, and
unloaded after their last link is released. `sysgo`, `q9sh`, `mdir`, `mfree`,
`procs`, `reboot`, `halt` and diagnostics remain resident. No filesystem or
server is needed for those recovery commands. If CMDS cannot be selected,
sysgo reports it and still starts the resident shell.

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
built-ins. `link name` adds one retained resident reference, and `unlink name`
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
ownership is in `ioman/ioman_arm64/process_paths.h`.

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
sh kernel/kernel_arm64/build.sh kernel/kernel_arm64/build/dhf
```
