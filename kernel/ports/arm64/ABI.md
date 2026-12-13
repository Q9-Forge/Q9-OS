# Q9 ARM64 development ABI

This is a local development contract, not a published ARM64 Q9 standard.
The existing service semantics and module-directory implementation are the
starting point; the register and pointer interfaces are specific to ARM64.

## Module image

Images use the portable Q9-System 88-byte common header, in little-endian
byte order. Sync is `0xff79` (bytes `79 FF`); the format revision is 2, matching
the Q9 ARM container profile. The old custom `0xA641` system-revision tag is gone.
Program type/language is program/object (`0x0101`); system modules use
system/object (`0x0c01`) with system-state and reentrant attributes (`0xa0`).
Header parity at 0x56 is the one's complement XOR of the preceding 43 words;
the XOR of all 44 words must be 0xffff.

The module ends with a four-byte field containing a zero byte followed by the
complemented CRC-24, most significant CRC byte first. Polynomial: `0x800063`;
initial accumulator: `0xffffff`; final XOR: `0xffffff`. Coverage includes the
header, body, alignment padding and the zero byte preceding the CRC. Processing
the complete module including its CRC must yield residue `0x800fe3`. M$Size
includes this trailer. CRC32 is no longer stored at 0x18: that field is m_needs;
0x1c is m_share, and 0x20 is m_symbol. All three are zero in current modules.

See [MODULE_FORMAT.md](MODULE_FORMAT.md) for the field map, references and
compatibility boundary. This establishes the documented common container and
CRC conventions; a verified ARMv7 sample also uses sync 0xff79. That ARM32 sample does not establish an ARM64 identifier or make
ARM32 code executable on AArch64.

A program entry is at offset 0x58, 4-byte aligned. The image is loaded at a
4 KiB-aligned address so AArch64 page-relative instructions remain valid.
Boot program code and constants are immutable resident images shared by all
processes. Each fork allocates a separate page-aligned data area and stack.
M$Data covers initialized writable storage plus BSS; M$Stack remains the
minimum working stack, with startup storage and requested extra memory added.
The kernel zeroes data, copies m_idata bytes, and applies m_idref code/data
pointer fixups. Pointer words are 64 bits for this native execution ABI.
Register x28 holds the process-data base and is reserved by the compiler.
GOT and unsupported relocation forms remain rejected at build time.
Entry receives x0 = a `q9a_fork_params` record on its private stack. The C
entry trampoline supplies x0 = parameter bytes, x1 = startup-record pointer.
Returning from the C entry invokes Q$Exit with its integer return value.

`build/modules/*.elf` files retain debug symbols and relocation records;
`*.mod` files are standalone ARM64 Q9 program images. Recovery commands are
bundled alongside the kernel system module; fifteen normal utilities are installed
as executable module files under the configured system device’s CMDS directory. Additional program/data modules
may be loaded from disk through Q$Load or the fork fallback.

## Kernel system module and boot handoff

`kernel.mod` uses the portable revision-2 header, parity and CRC. There is
one ARM64 kernel binary for Pi and QEMU. It is linked at zero, with an entry
offset of `0x800`, and must be loaded on a 4096-byte boundary. The two loaders
currently use `0x00200000` and `0x40300000`; neither address is a kernel constant.

The kernel's immutable image includes the initialized-data load copy. Writable
state is at load-base + `0x200000`; BSS and the 64 KiB kernel stack are reserved
by the common linker layout. M$Data describes the runtime extent following the
file image and M$Stack describes the stack. The native profile at `0x58` is
`<QII`: magic `0x315049434b394151`, fixup count, reserved zero, followed by sorted
32-bit offsets into initialized writable data. Each record identifies an aligned
64-bit pointer to which entry adds the actual image base. The build rejects
absolute code relocations and fixups outside writable data. No executable or
checksummed bytes are changed at entry. M$IDATA and M$IDREF remain zero for
this kernel-specific profile; user and device module data tables are unchanged.

At EL1 entry, x0 points to `q9a_boot_info` (`boot_info.h`), and x1 points to
`q9a_boot_environment` (`boot_environment.h`). The latter has a magic, ABI and
structure size, physical loader/stream/module bounds, an opaque firmware context,
and up to 64 sorted page-aligned usable memory ranges. An optional loader-owned
`activate_memory` callback enables platform MMU/cache mappings after the kernel
validates and places boot modules; its entry must be inside the loader region. Loaders exclude firmware,
boot images, module scratch, kernel state and stacks from those ranges. The
kernel rejects unsupported contracts and memory overlapping known boot regions.
The raw-stream magic makes count a byte length and modules a byte-buffer pointer;
the kernel checks every module and builds the normal start/end/ABI directory.
The legacy embedded loader can still supply the ordinary module directory.

A system module named `platform` exports `q9a_platform_init`. It fills a
versioned `q9a_platform_ops` with idle, power/reset and optional firmware-call
callbacks. The kernel validates callback addresses against the module and holds
a permanent link. IOMan receives the optional firmware service without the
kernel knowing its hardware meaning. Timer and interrupt-controller operations
remain in the init-selected ticker module. The platform module has no user
syscall interface. The kernel itself contains no board-selection conditionals,
firmware parser, device registers, or fixed physical link address.

The kernel has one permanent directory link and cannot be forked as a user
program. These are native ARM64 contracts, not a claim that a 68k or x86 kernel
can run unchanged under this loader.

## Service entry

`svc #0`, service number in x8, arguments in x0/x1 or the service-specific
parameter block. x0 returns a result or a negative error; Q$Wait also returns exit status in x1. Other integer registers
are saved/restored, and so are the FP/SIMD registers: EL0 may use them (`CPACR_EL1.FPEN`), and every
exception frame holds `fpcr`, `fpsr` and `q0`-`q31` after the integer state (800 bytes, `struct frame`).
The kernel itself is built with `-mgeneral-regs-only`; only `context.S` touches the FP/SIMD registers. Snapshot structures in `abi.h` use explicit-width fields.
This does not implement the x86 parameter-block or 68k register ABI.

| Service | Number | Arguments and result |
|---|---:|---|
| Q$Exit | 17 | x0 status; no return |
| Memory snapshot | 20 | x0 writable `q9a_memory*` |
| Module snapshot | 21 | x0 index, x1 writable `q9a_module*`; -1 at end |
| Process snapshot | 23 | x0 index, x1 writable `q9a_process*`; -1 at end |
| Yield | 24 | no arguments |
| Q$Link | 32 | x0 name, x1 type/language (zero fields wildcard; 0x10000 retains a system link); returns module address in x0, execution address in x1 |
| Q$Load | 33 | x0 filename, x1 mode (0/4 execution directory, 1 data directory, 5 read+execute; 0x100 retains a system link); returns module/execution addresses |
| Q$UnLink | 36 | x0 module address, x1=0; release one global explicit reference |
| Q$UnLoad | 37 | x0 module name, x1=0; release one global explicit reference by name |
| Q$AProc | 4 | x0 PID, x1=0; activate another live process |
| Q$SSpd | 59 | x0 PID (zero=self), x1=0; suspend a live process |
| Q$GetSys | 41 | x0 supported global offset, x1=2; returns unsigned 16-bit value |
| Q$SetSys | 81 | x0 supported global offset, x1=2, x2 unsigned 16-bit value; group-zero only |
| Q$ID | 26 | x0 writable `q9a_identity*`, x1=0; returns zero or negative error |
| Q$SPrior | 51 | x0 PID, x1 unsigned 16-bit priority; returns zero or negative error |
| Q$SUser | 52 | x0 unsigned 32-bit group/user owner, x1=0; returns zero or negative error |
| Q$Chain | 39 | x0 pointer to `q9a_fork_request`, x1=0; replaces the current program; never returns |
| Q$Fork | 40 | x0 pointer to `q9a_fork_request`, x1=0; returns PID or negative error |
| Q$Icpt | 27 | x0 handler, x1 private data base (0 = current), x2 return trampoline; null handler unregisters |
| Q$RTE | 47 | x0=0; restore the interrupted frame; valid only inside an intercept |
| Q$Send | 48 | x0 PID (0 = same-owner peers), x1 signal code; returns 0 or negative error |
| Q$SigMask | 53 | x0=0 clears, 1 increments, -1 decrements the signal mask |
| Q$SRqMem | 55 | x0 requested bytes (u32; 0xffffffff = largest), x1 color (u16); returns address in x0 and granted bytes in x1 |
| Q$SRtMem | 56 | x0 allocated address, x1 byte count (u32); returns zero or negative error |
| Q$Sleep | 54 | x0 32-bit sleep request; 0 indefinite, 1 yield, n waits n-1 ticks; bit 31 selects 1/256-second units. Returns x0=0, x1=0 on uninterrupted completion, or x1 interrupting signal |
| Q$Wait | 66 | x0 child PID (0 = any), x1 timeout ticks (0 = indefinite, 1 = poll); returns x0 PID, x1 status, x2 remaining ticks/poll result; -226 if no matching child |
| Console write extension | 0xF0 | x0 buffer, x1 byte count (max 4096) |
| Tick counter extension | 0xF1 | returns elapsed ticks |
| Console read extension | 0xF2 | x0 flags (0 or NOTIFY_CHILD=1); returns a byte, or -2 for a completed child when opted in; blocks otherwise |
| Power extension | 0xF3 | x0 = 0 shutdown, otherwise reboot |
| Module-byte snapshot | 0xF5 | x0 readable `q9a_module_read*`; index, offset, length (max 4096), writable destination buffer |
| Free-segment snapshot | 0xF4 | x0 index, x1 writable `q9a_segment*`; -1 at end |

Only this subset is implemented. Unsupported service numbers return -1.
The service numbers reuse Q9 names where appropriate, but these simplified
parameter and snapshot interfaces are not claims of full service compatibility.

Process descriptors are allocated from the system arena as needed. The PID
pointer table starts with `m_procs` entries (default 16) and doubles when full,
up to 65535 entries, unless `B_EXPTBL` (compat bit 3) disables expansion. A foreground shell waits for its exact child;
background children remain collectable by `wait`. Exit releases its primary and explicit module
links and immediately frees private data/BSS and stack; wait
reclaims the retained process descriptor and exit status. Live orphaned
children become parentless (parent PID 0); their descriptors are freed immediately
on exit without a waiter. A synchronous EL0 fault terminates
the process with status 128 + exception class; an unexpected EL1 exception
prints a register diagnostic and stops the kernel.


## Q9-Tools adapters

The native runtime in `Q9-Tools/ports/common` translates the existing tools' C
interfaces into these services: `q9_gblkmp`, `_os_get_moddir`, `_os_get_prtbl`,
`_os_gprdsc` and `_os_sleep`. `_os_get_prtbl` returns a count followed by live
32-bit PIDs; `_os_gprdsc` returns native-width ARM64 snapshots, not an x86 or
68k descriptor. Module snapshots include static-storage size; process snapshots
include total private allocation, source-module address and actual call/tick
counters. `mfree`'s legacy map is explicitly range-checked before converting
addresses/sizes to its 32-bit element format.

## Ticker system module

`tkvirt` is a separate PIC system/object module with supervisor/reentrant
attributes, no mutable BSS and no private stack. Its EL1 entry receives the
kernel-owned operations table defined in `system.h`. The kernel validates
its ABI and function addresses, retains a permanent module link, and uses
its acknowledge, complete, arm and stop operations for GICv2 timer IRQ 30.
The ticker is required at boot. Absolute deadlines maintain 100 Hz ticks.
EL0 timer interrupts save all integer and FP/SIMD registers and schedule the next ready
process. Services mask IRQs; the idle EL1 loop enables them around WFI.
Process snapshots include a preemption counter.

## init configuration module

`init` uses system/object type, supervisor/reentrant attributes, read-only
permissions 0111 and no BSS or stack. Its `m_exec` is the module-relative offset
to the portable Q9-System `init_data` configuration record, not executable code.
The kernel uses the existing portable `Q9X_InitParse` reader and additionally
validates this port's supported profile before initializing I/O or processes.
The table need not start at 0x58. Strings are module-relative offsets; zero
means an optional empty string. Nonzero strings must terminate between the
end of the 0x76-byte table and the module name, within their length limits.

Offsets below are relative to `m_exec`, and multibyte values are little-endian:

| Offset | Field | ARM64 behavior |
|---|---|---|
| 0x00 | m_maxmem | zero; memory comes from boot handoff |
| 0x04 / 0x08 | m_site / m_cputyp | descriptive metadata |
| 0x0c / 0x10 | installation / revision strings | descriptive metadata |
| 0x14 / 0x18 | sysgo / parameters | initial process and arguments |
| 0x1c / 0x20 | system device / console | initial directories and standard paths |
| 0x24 | extensions | empty; unsupported |
| 0x28 / 0x2c / 0x30 | ticker / RTC / IOMAN | ticker, RTC and IOMAN names active; default RTC rtvirt |
| 0x34 / 0x38 | accounting / memory list | zero; unsupported |
| 0x3c / 0x3e | m_procs / m_paths | initial PID-table entries, 1–65535; fixed system-path limit, 3–64 |
| 0x40 / 0x42 | m_events / m_ticksec | zero events; 100 Hz only |
| 0x44 | m_slice | 1–100 timer ticks per time slice |
| 0x46 / 0x48 / 0x4a | system priority / minimum priority / maximum age | unsigned 16-bit values; defaults 128 / 0 / 0 |
| 0x4c / 0x4e | dispatch entries / CPU flags | 256 / 0 only |
| 0x50–0x55 | time zone / version metadata | zone zero; version metadata reserved |
| 0x56 | m_compat | default 0; optional 1: ignore sticky attributes; 4: skip clock initialization; 8: disable process/module-table expansion |
| 0x58 | max signals | 2–32 per process; default 32 |
| 0x5a / 0x5e | pre-I/O list / cache list | empty; unsupported |
| 0x62–0x75 | reserved | zero |

The JSON build frontend in `init_module.py` supplies these standard fields.
`boot_parameters` from the former custom layout has been removed. Unsupported
features are rejected at build and boot, rather than silently ignored. The init
module remains permanently linked. This adopts the portable record layout;
AArch64 execution, boot handoff and supported limits remain Q9 port choices.

The module-byte snapshot copies only bytes inside a registered resident module.
Requests may be read from the caller's shared module, private data, or stack.
Destinations must lie in private data or the stack; shared code is not writable
through system calls.
It does not link the module or expose arbitrary physical memory. Indices
enumerate occupied directory slots; they can change after a disk
module is loaded or removed. Snapshot/read pairs should be refreshed when
concurrent processes change the module directory.

Process snapshots also carry elapsed age in 100 Hz ticks, last service
(`UINT64_MAX` before any SVC), and successful console bytes read/written.
Age is measured with the physical counter from process creation. A blocked
console read is counted as transferred only when a byte is delivered.
The Q9-Tools procs adapter reports F$calls as total calls minus I/O calls,
keeps raw user/system ticks for `-x`, and reports zombie exit status in Sig.

## Shell background completion

`Q9A_WAIT_NOHANG` polls without blocking. It applies the same owned-child
and exact-PID rules as a blocking wait, reclaims completed children, and
returns zero only when a matching child exists but has not exited. Out-of-range
PIDs and timeout values fail with -225 without collecting another child.

Console reads optionally request `Q9A_READ_NOTIFY_CHILD`. A child exit wakes
an opted-in blocked reader with `Q9A_READ_CHILD` (-2), leaving pending UART
input untouched. A completed child already present when the read starts also
produces this event, closing the poll/read race. Ordinary reads with flags
zero keep their existing behavior. The event does not transfer a byte and
does not itself collect the child.

`q9sh` reads whole command lines with I$ReadLn. SCF owns editing, echo and
serialization, including readers that separately open the same console unit.
The old optional bootstrap Q$Read child event remains available for compatibility.

The native F_WAITID service is 67: x0 child PID, x1 signal, x2 wait flag,
x3 timeout. Native flags are 0 (wait), 1 (WT_SIGNAL), and 2 (WT_RELEASE).
Only the caller's direct children are valid targets (otherwise -224).
Signal registration/release returns immediately; registering an already dead
child sends the signal immediately. Registration never collects its descriptor.
A blocking wait returns PID/status/remaining ticks in x0/x1/x2, like Q$Wait;
a signal interrupts WaitID with -233 and the signal in x1. Threads and daemon
notifications are not yet supported.

For background commands q9sh registers signal 200 and collects completed children
from its intercept. SCF retains and redraws partially edited input when the
intercept prints a completion message. The last 32 statuses remain available
through `wait`. While executing a foreground command, collection/reporting is
deferred; interrupted exact-PID waits resume until that command finishes.

## IOMan services

The resident lowercase `ioman` Sys module reuses the CPU-neutral C path core.
`scf` and `rfm` are FMan modules; `scpl011` is a driver module. All entry tables
and mutable contexts use native pointers, without storing them in the shared
core's 32-bit operation arguments. The kernel validates user ranges before
dispatch. Boot/fault diagnostics may still write the UART directly.

The service numbers follow the Q9-System I/O table; this is a native AArch64 register ABI,
independent of the 68k and x86 calling conventions. SVC #0, x8 selects service.
Results are returned in x0, with negative Q9 error codes on failure.

| Service | Number | Arguments | Result |
|---|---|---|---|
| I$Attach | 0x80 | x0 device name, x1 mode | opaque SCF attachment token |
| I$Detach | 0x81 | x0 attachment token | 0 |
| I$Dup | 0x82 | x0 process path | new process path |
| I$Create | 0x83 | x0 NUL-terminated pathname, x1 mode, x2 permissions, x3 size (u32) | process path; existing files truncated unless EXCL/APPEND |
| I$Delete | 0x87 | x0 NUL-terminated pathname, x1 mode (data or execution 0x04; directory 0x80) | zero or negative error |
| I$MakDir | 0x85 | x0 pathname, x1 mode (data/execute selection), x2 permissions, x3 size (u32) | zero; no caller path allocated |
| I$Open | 0x84 | x0 NUL-terminated pathname, x1 mode | process path |
| I$ChgDir | 0x86 | x0 pathname, x1 access mode (0–3=data, 4–7=execution) | zero |
| I$Seek | 0x88 | x0 path, x1 absolute position | zero |
| I$Read | 0x89 | x0 path, x1 buffer, x2 count | bytes read; -211 at EOF (zero-length requests return zero) |
| I$Write | 0x8a | x0 path, x1 buffer, x2 count | bytes written |
| I$ReadLn | 0x8b | x0 path, x1 buffer, x2 count | bytes read |
| I$WritLn | 0x8c | x0 path, x1 buffer, x2 count | bytes consumed |
| I$GetStt | 0x8d | x0 path, x1 code; option buffer x2, size x3 | zero for options, scalar otherwise |
| I$SetStt | 0x8e | x0 path, x1 code, x2 buffer, x3 size | zero |
| I$Close | 0x8f | x0 path | zero |

Each process has 32 local path slots. The kernel issues system-state I$Open calls using `init.console` to establish
0 for console input and 1/2 for output/error. IOMan attaches the descriptor
and its manager/driver on that first open; initialization does not read init. Fork inherits references;
Dup creates another reference. Shared paths share position and access mode;
only the last close closes the backend. Exit closes all references. The
system path table has 64 slots; RFM has 32 wire handles. Mode 0 opens for metadata only (GetStt/Seek/Close), 1 reads, 2 writes, and 3
allows both. Mode 0x04 selects execution-relative resolution and requires host
execute permission for RFM files, including absolute paths; execute-only mode
also allows reading executable bytes. Flag 0x40 requests non-sharable access.
RFM rejects an exclusive open while any matching path exists, and rejects all
new opens while an exclusive path remains live. Inherited and duplicated paths
retain their access and exclusivity until the last close. Flag 0x80 opens a
directory; directory write access is rejected. Resolved pathname limit:
255 bytes, with case-insensitive device component `/term` or `/dd`; filename
case is preserved. Transfer limit: 4096 bytes. RFM positions/sizes are 32 bits.
GetStt supports SS.Size (2), SS.Pos (5) and SS.EOF (6) on RFM only; SS.EOF
returns scalar 0 or 211. Unknown status codes are rejected without wire I/O.
RFM status-bearing reads distinguish EOF (-211), host read errors (-245), and invalid paths (-201).

SCF raw reads block through the scheduler when no byte is available. ReadLn
preserves its edited line across waits, echoes characters, handles BS/DEL and
Ctrl-U, returns CR on line end, and treats an initial Ctrl-D as EOF. The default
logical unit uses Ctrl-C/Ctrl-E for interrupt/quit; these terminate the read with
EOS_BSIG (-233) and deliver S_INT/S_QUIT to its reader. WritLn
stops at CR and emits LF. Raw reads/writes preserve other bytes. This is a small
native SCF profile, not the complete 68k option/status implementation.

The compatibility services 0xf0/0xf2 now use IOMan paths 1/0, including the
legacy optional child-completion input notification. The former private RFM service
0xf6 is retired and returns the ordinary unknown-service result (-1).
RFM still polls with IRQs masked, bounded to 500 ms per transaction; SCF
input waits are scheduler-aware. A failed RFM stream is retired until reboot.
Dynamic attach/detach and disk-backed executable loading remain future work.

## Console descriptor profile

The lowercase `term` Desc module uses its entry offset for a constant table,
not executable code. IOMan resolves it only in response to I$Open, using the
pathname supplied by the kernel or caller. Its named manager/driver are linked
and their native callback addresses checked before use. The descriptor and
attachment references remain resident. Failed attachment unlinks acquired
references. The initial process starts with an empty path table; the kernel's
I$Open service calls allocate 0, 1 and 2. A child inherits those references.

The kernel's EL1 I$Open entry and the EL0 SVC path reach the same IOMan service
dispatcher; only EL0 user ranges need the user-pointer validation step. The
kernel does not execute a nested SVC during bootstrap.

The descriptor has a Q9 LP64 dd_com/SCF organization and versioned native
extension. Path and logical-unit options are separate. The concrete sizes,
mapping-type numbers and extension are Q9 ABI choices, with no external
compatibility claim. See [term format](../../../driver/scf/scpl011/desc/README.md).
GetStt/SetStt support the SCF path-option buffer at native code 0. The current table supports
one attached SCF logical unit and up to `Q9A_REMOTE_DEVICES` (4) remote drives (RFM or DHF).
Alternative output devices and dynamically attaching multiple UARTs remain future work.

## SCF path-option services and tmode

Native status code `Q9A_SS_PATHOPT` (0) uses x2 as the option-buffer pointer
and x3 as its exact 560-byte size for I$GetStt/I$SetStt. The kernel validates
that range before IOMan dispatch. Scalar RFM status codes retain their existing
register interface. SCF copies a snapshot on GetStt and validates the complete
candidate on SetStt before committing. EOR is read-only; runtime column/error
values are preserved. Nonzero mapped pointers/strings and unsupported settings
are rejected. Invalid inputs return -225; pending readers make a set return
-250. No partial update is applied. Separate opens retain descriptor defaults;
dup/fork references share the same system path and options. Public port
adapters are `_os_gs_popt` and `_os_ss_popt` in `sg_codes.h`. `tmode` is built
from Q9-Tools and implements the supported subset of option changes.

## Remote device attachment

The `dw0` Desc module names `rfm` (FMan) and `dwio` (Drvr). On I$Open, IOMan
resolves those names and validates/initializes their callback interfaces.
RFM implements file transactions; dwio implements the byte transport. Kernel
startup has no special RFM initializer. The native path resolver substitutes Init's
system device for a leading `/dd` component before attachment. The device
opens lazily and both directory slots store the physical path. The host-root translation, access mode, MMIO window,
slot count/stride and timeout are descriptor configuration. This native remote
descriptor extension and device-type 0x8000 are Q9-specific. Failed attachment
rolls back module links; successful attachments remain resident until reboot.

Each remote drive gets its own manager and transport state block from the kernel
(`remote_count` blocks of `remote_size` and `transport_size` bytes in
`q9a_io_dependencies`), its own 32 backend paths and its own deferred closes. A process
has at most one pending remote request; IOMan records the drive it went to. Poll and
interrupt calls go to every attached drive. A descriptor whose manager, driver and port
equal those of an attached drive is another name for that drive (for example `/h1` for
the `/dd` hardware): it shares the drive instead of a second attachment, which would
reuse the same host handles. Requests through such a name carry the drive's own device
name, because RFM accepts only the name it was attached with.

The private byte-transport interface is `Q9A_DWIO_ABI=3`. It supplies completion-interrupt and worker-wait callbacks alongside two-buffer
`writev`; IOMan validates it with the other driver callbacks. RFM submits
WRITE/WRITLN's existing five-byte header and payload as one two-descriptor virtio
chain, so each write uses one TX notification and completion instead of two.
Payloads up to the 4096-byte I/O limit are supported; the previous transport
rejected payloads larger than its 512-byte staging buffer. No wire opcode,
framing or completion-status change is involved.

Transmit data is copied into driver-owned header/payload buffers before it is
published. Those buffers persist after a timeout, so a delayed device never
references a returned user buffer or a stack-local header. Receive copies operate
on available contiguous packet spans. Transactions still poll with IRQs masked;
this change does not make remote I/O asynchronous. Rebuild dwio, RFM and IOMan
together for the internal interface change.

Validation: `tests/dwio_test.py` checks the 2-to-1 notification/completion count,
4096-byte payloads, ring wraparound, RX boundaries, malformed completions and
owned storage after timeout under ASan/UBSan. `tests/rfm_wire_test.py` verifies
unchanged WRITE/WRITLN framing and status errors. `tests/rfm_test.py` writes and
reads back 271872 binary bytes with 511/512/513/4095/4096-byte boundary cases.

## Directory reads and entry metadata

I$Open accepts bit 0x80 combined with read mode for RFM directory access.
SCF rejects directory mode. RFM sends that mode in context OPEN; ordinary
I$Read then returns 32-byte directory records with 29-byte high-bit-terminated
names and three-byte opaque IDs. Directory handles support seek and close.

Native I$GetStt code 0x20 (SS.FDInf) takes x2 pointing to a 260-byte
`q9a_fd_info` block and x3 equal to 260. Its first u32 is a nonzero 24-bit ID;
the remaining 256 bytes receive the server's synthesized Q9-System file descriptor.
The kernel validates the buffer, IOMan dispatches through the directory's file
manager, and RFM performs the request through dwio. Invalid sizes/IDs return
-225, and using a file handle returns -203. The wire operation always returns
256 bytes without a separate error status, so missing metadata cannot always
be distinguished from synthesized defaults. IDs are not physical sectors.
The public adapters `_os_open`, `_os_read`, `_os_close`, `_os_gs_fdinf` support
the canonical `dir` command; `_os_read` reports EOF as 211 with count zero.

## Current data and execution directories

Each process has independent, canonical data and execution pathnames, inherited
by value at fork. The kernel seeds both initial directories from the validated
`init.system_device` string; IOMan does not read init. Seeding is lexical only,
so console-only boot does not need a running remote server. Ordinary relative
I$Open uses the data directory; mode flag 0x04 selects the execution directory and
is removed before backend dispatch. Absolute names select their own device.
I$ChgDir (0x86) takes x0 pathname and x1 access mode. The execution bit (4)
selects the execution directory. Otherwise the call changes the data directory.
Read and write bits are accepted, including Q9_UPDATE (3) from the shell.
Other bits return error 203. The call resolves,
opens the target as a directory, and closes that validation path before
committing; failure leaves the old directory unchanged. No local path slot is
consumed by a successful change. The lexical normalizer supports dot and
multi-dot parent components, clamping parents at the selected device root.

Native service Q9A_DIRECTORIES (0xf7) takes x0 pointing to a 512-byte block
containing data[256] and execution[256], with x1 zero. User ranges are checked.
The public `q9_get_directories` adapter and `pwd`/`pwd -x` expose the snapshot.
Shell builtins `chd` and `chx` run in the shell process and reject background
execution. They do not alter another process's directories. `dir` defaults to
the current data directory; `dir -x` and `dump -x` use execution-relative opens.
Directories are currently stored as canonical pathnames, not persistent remote
cookies/handles; host renames can invalidate them. Command execution still
prefers resident modules, then loads missing commands from the execution directory.

RFM CREATE uses context opcode 0x11; WRITE/WRITLN use 0x08/0x0a.
WRITE/WRITLN return one status byte; the guest waits for host completion and
propagates write errors, including E$Write (246). CREATE truncates existing files by default.
Mode EXCL (0x10) atomically refuses an existing file with E$CEF (218); APPEND
(0x20) preserves its contents and starts at EOF. Creation permissions are
applied through SS.Attr; mode 0x2000 requests initial size through SS.Size.

I$Delete resolves the name in the calling process data/execution directory,
requires a writable remote descriptor, and uses context DELETE opcode 0x15.
It allocates no local or remote path slot. The host rejects deletion while a
path for the same file is open (E$Share, 253), including hard-link aliases.

RFM uses status-bearing existing READ (0x07) and READLN (0x09). Responses are one
status byte, a big-endian two-byte count and that many payload bytes. Errors
carry a zero count. Existing WRITE/WRITLN return one status byte. No new
read/write opcodes are allocated; earlier clients must be updated to consume
status bytes.
Rebuild the Swift DriveWire server together with this guest version.

Sleep conversion is performed by the kernel at its 100 Hz clock rate. For
high-bit requests, zero low bits mean indefinite sleep; other values are
converted with integer division, clamped to at least one tick, then reduced
by one. Conversion overflow saturates at the longest 32-bit duration. A
one-tick result yields immediately to another ready process. Signal delivery wakes a sleeper; x1 identifies the interrupting signal.
Sleep and wait clear the signal mask before blocking.

Mode-zero handling is isolated in the native adapter: the shared 68k I/O core
retains its existing zero-mode convention. SCF metadata-only paths support
status requests while denying reads/writes; SCF execute/exclusive opens return
E$BMode because those modes are not implemented for console devices. RFM uses
the host account's permissions, rather than emulating Q9 owner/group identities.

## Fork and startup contract (execution ABI 0xa647)

The former two-string fork call and raw parameter-pointer entry are replaced.
All guest program modules and their boot bundle must be rebuilt together;
0xa641 and 0xa643 bundles are rejected. The portable module header revision stays 2.

`q9a_fork_request` is a 32-byte native parameter block:

| Offset | Width | Meaning |
|---|---|---|
| 0 | 64 | module-name pointer, NUL-terminated, at most 31 bytes |
| 8 | 64 | parameter-byte pointer; may be null for zero bytes |
| 16 | 32 | extra working-stack memory, maximum 16 MiB subject to available heap |
| 20 | 32 | exact parameter byte count, 0–4096 |
| 24 | 16 | priority; zero inherits the caller's priority |
| 26 | 16 | copy the first 0–32 local path slots, preserving holes |
| 28 | 16 | type/language filter; program/object or compatible wildcards |
| 30 | 16 | orphan flag; currently must be zero |

The kernel copies the request and all parameter bytes before creating the
child. Embedded NULs are preserved. A separate trailing NUL is added outside
the recorded parameter length for existing C programs. Invalid pointers,
unsupported filters/flags and over-limit requests return -225 without creating
a child. Full process tables return -229, allocation failure returns -207,
and module lookup/validation failures return their specific errors. Parent memory is never
used as the child's parameter storage.

`q9a_fork_params` is the 48-byte AArch64 counterpart of the documented startup
structure: process ID (u32), owner (u32), priority (u16), inherited-slot count
(u16), parameter size (u32), memory size (u32), reserved zero (u32), followed
by 64-bit parameter, memory-end and primary-module pointers. The parameter
pointer is at byte 24. The record and byte buffer sit above the initial SP;
at least the module's requested working stack plus extra memory remains below.

Memory size is total granted private data and stack reservations (including
alignment), memory-end is the usable stack top, and the primary-module pointer
identifies the shared resident module. Code bytes are not charged to each
process. Owner is inherited from the parent; the initial process starts as
owner zero. Q$SUser changes the live owner; startup records retain entry-time
values. Password/account database support and orphan creation remain pending.

Ready tasks use priority-based aging: each enqueue resets its age to priority
and increments other ready ages, saturating at 65535. The greatest age runs;
equal ages use circular order. A newly ready higher-priority task can preempt
at a user/kernel boundary or timer interrupt. The configured tick quantum is
retained for ordinary completed services. Snapshots expose priority and queue
age; `procs` reports actual priority. Initial priority defaults to 128 and may
be configured over the full unsigned 16-bit range. Minimum-priority and
maximum-age policy are configured in init and may be changed at runtime.

The shell copies paths 0–2 only. Diagnostics can request auxiliary inherited
paths explicitly; duplicated/inherited paths keep the same access and reference
counts. Current/execution directories are inherited independently of path count.
The shell's 127-character line limit remains separate from the native 4096-byte
fork limit. Shell helpers continue passing C text without an appended CR;
explicit parameter bytes, including a caller-supplied CR, are preserved.

## Shared code and private data (execution ABI 0xa647)

The packager links code/constants into `.image` and writable storage into
`.data`/`.bss` at a separate link-time VMA. It reserves x28, disables linker
relaxation, and converts data-target ADRP instructions into ADD instructions
based on x28. Low-12-bit ADD/LDST references retain their linked offsets. Code
is transformed only at build time and is never patched during fork. Unsupported
private-data instruction forms, GOT use and unsupported allocated sections
fail the build. Bare assembly must preserve x28 when it accesses private data.

m_idata points to two little-endian u32 values: leading zero-fill/data offset
and initialized byte count, followed by those bytes. m_idref holds the portable
code-pointer list followed by the data-pointer list. Each group has u16 high
position bits, u16 count, and that many u16 low offsets. Each list ends with
zero/zero. Entries identify aligned 8-byte words in initialized private data.
Code-pointer values receive the shared module base; data-pointer values receive
the private data base. Each list must be sorted/unique, and no word may occur
in both lists. Targets, ranges, terminators and destination capacity are checked
before any initialization writes. The process data register points at
`data + m_dbias`; idata/idref pointer fixups still use the allocation base. RV64
uses `m_cbias` as a second reserved-register data base when references need two
immediate windows. Code bias remains unsupported.

Initialized scalar data, null pointers, BSS, code/function pointers and pointers
to private data (including interior pointers and one-past targets) are supported.
System modules retain their kernel-supplied-state model and old linker profile.
The AArch64 ELF remains a symbol/debug artifact: its data VMA is a placeholder;
actual data addresses are obtained from x28. Packaged module instructions contain
the rewritten references. The MMU is still off, so syscall write checks do not
provide protection against arbitrary direct user instructions.

PIDs are reusable indexes into the expandable process table, starting at 1.
Live and uncollected zombie descriptors reserve their IDs. `wait`, automatic
shell collection, or parent-exit cleanup releases the descriptor and permits
reuse. Retained shell status-history entries do not reserve kernel PIDs.

Ready processes occupy an intrusive queue ordered by decreasing age, with FIFO
ordering for equal ages. Scheduling examines only ready processes. Sleeping
and timed-wait queues are ordered by deadline; only expired heads are woken.
Pending reads and zombies have separate queues. Running and suspended processes
belong to no queue. Ready-queue aging and minimum-priority/maximum-age policies
are preserved. Descriptor and path storage is returned on collection and exit,
respectively; expanded PID pointer tables remain allocated for reuse. The system
arena is 16 MiB, so available RAM in that arena can limit processes before
the PID range is exhausted. Module storage grows independently; system-path capacity remains fixed.


## Signals and timed waits (execution ABI 0xa647)

The native signal numbers are S_WAKE=1, S_QUIT=2, S_INT=3, S_KILL=4,
and S_HANGUP=5. Other nonzero 32-bit codes may be sent. A live PID is
required (-224 otherwise); invalid parameters return -225. Group-zero users may
send to any process; other owners may send only to the same owner (-164
otherwise). PID zero broadcasts to same-owner peers, excluding the sender.
Broadcast attempts all eligible recipients and returns a recipient error if any fail.
Signal registrations, queues and masks start empty on fork.

S_WAKE only wakes a sleeping process and never queues, invokes a handler or
terminates a process. S_KILL terminates immediately with status 4 regardless
of mask or handler. Other signals queue in FIFO order. A process without an
intercept terminates with the delivered signal as its exit status. The init
m_maxsigs field selects queue capacity. One slot is reserved for an I/O-deadly
signal (code below 32) until such a signal is queued. A full queue returns
-233 without accepting the signal.

Q$Icpt validates aligned handler and return-trampoline addresses within the
caller's resident code/constants. The data base must be zero or the caller's
private data base. The handler receives x0=signal, x1=remaining queued count,
x28=registered data base and x30=return trampoline. `programs/start.S`
provides `q9a_signal_return`, which invokes Q$RTE. [`programs/user.h`](../../../lib/q9rt/native/programs/user.h) exposes
`intercept(handler)` and `wait_for(child, timeout)` helpers. A handler may return
normally. Q$RTE restores all integer registers, SP, PC and PSTATE from a
kernel-owned frame, then drains additional unmasked signals before resuming.
It supports mode zero only; use outside a handler returns -225.

Delivery increments the mask; Q$RTE decrements a nonzero mask. Handlers are
nonrecursive unless they clear the mask or call sleep/wait, which clear it
automatically. Up to four intercept contexts may be active. Further signals
remain queued until a context becomes available. An invalid/insufficient
user stack terminates the process with the signal as its status.

Signals wake sleep and wait even while masked; interception waits until the
mask clears. A wait interrupted by a signal returns child PID/status zero and
remaining timeout in x2, leaving children available for later collection.
A non-deadly signal suspends a blocked read while its handler runs, and
Q$RTE resumes that read. Further reads inside such an intercept return -250
until the pending read resumes or is canceled. I/O-deadly signals cancel
active and suspended reads, release IOMan's reader ownership, discard SCF's
partial line, and complete native reads with -233 (legacy byte reads: -1).
The interrupting code is returned in x1. A masked pending I/O-deadly signal
also prevents a new read from blocking. Process exit cancels owned reads.

Q$Wait accepts a full 32-bit timeout: zero waits indefinitely; one polls;
values above one wait that many ticks (without sleep's n-1 adjustment).
Bit 31 selects 1/256-second units. Zero low bits in that format mean an
indefinite wait. Nonzero durations convert at 100 Hz, rounded down with a
minimum of one tick. Success returns the child PID/status and unused time
in x2, preserving high-bit units. Poll returns x2=1 on collection or zero
when no matching child has finished. No matching children returns -226;
a finite timeout returns -0x70001 with status/remaining zero, without reaping
a later child. Invalid PID/timeout widths return -225. The two-argument SVC
wrappers declare x2 clobbered because wait may return it.

IOMan/SCF interface ABI 13 supplies per-service completion tokens, poll/interrupt
callbacks and forced path cleanup, plus kernel fiber-switch/counter callbacks.
It retains arena allocation/release for dynamically allocated per-process path
descriptors and an expandable PID index.
It retains read cancellation, create metadata and SCF keyboard signal results. All modules and the kernel
must be rebuilt together; older execution ABIs are rejected.
Validation: `tests/signal_test.py` exercises these interactions in QEMU,
including partial-line cancellation followed by a clean read.

## Disk module loading (execution ABI 0xa647)

Q$Fork first looks for a resident program by name. If absent, it opens the
name in the caller's execution directory through native IOMan/RFM, loads the
file and transfers the first module's link to the child. Explicit filenames
containing `/` always use file lookup. The filename may differ from the module's
internal name. Once loaded, resident lookup uses the internal name. Initial
boot still requires its configured initial program to be resident.

The build stages `rootfs/DD/CMDS`; the normal launcher provisions that directory
on the DriveWire share, and sysgo selects it before starting the shell. Fifteen
utilities are excluded from the default boot bundle and loaded on demand.

`load`, `link` and `unlink` are separately forked shared Q9-Tools commands
installed in /dd/CMDS; q9sh has no module-management built-ins. Every successful
Q$Link or Q$Load adds one explicit module-directory reference. These references
survive normal exit, faults, signals and Chain. Exit and Chain release the old
primary module reference only; kernel/device references remain separate.

Q$UnLink by module address and Q$UnLoad by name each release one explicit
reference, including a reference created by another live or exited process.
Module read permissions apply; ordinary users do not need group-zero privilege
to create or release an accessible explicit reference. Neither call can consume
a running process's primary reference or a kernel/device reference. With no
explicit reference left, named unload reports E$ModBsy for a referenced module;
address unlink reports E$MNF unless the existing idle-sticky retirement rule applies.
Sticky load and idle module retirement remain privileged extensions.

The old Q9A_LINK_KEEP (0x10000) and Q9A_LOAD_KEEP (0x100) bits are accepted as
no-ops for existing binaries. New tools use ordinary Q$Link/Q$Load calls without
these bits. `q9_link_resident`, `q9_load_resident` and `q9_unload_resident` remain
bring-up adapter names pending the shared OS-9 library transition.

Immutable bytes of an explicitly linked module can be read as syscall source
buffers by callers with module read permission. Module data is not made writable.
The last explicit unlink removes that access unless the module is the caller's
primary image. Fork takes its own primary reference; it does not duplicate explicit
references. Nonreentrant modules reject another link while busy.

The loader reads a sized RFM file in chunks of at most 4096 bytes. Maximum file
size is 2 MiB. The module directory starts at 64 slots and doubles as
needed, unless `B_EXPTBL` disables expansion. Programs and data modules
are supported; disk-loaded system modules/drivers, dependency tables,
resident revision replacement and SCF stream loading are not yet
supported. Existing same-name/type modules are reused. A mixed group whose
first module is already resident but later members are new returns -209
without installing anything; load the group before linking its first member.

Every module in a file is validated before directory changes. Header bounds,
parity, full CRC-24, program profile, stack bounds and native idata/idref tables
are checked. Privileged program attributes and unsupported module types are
rejected. Concatenated files must consist entirely of valid modules, without
trailing garbage or duplicate name/type pairs. Failure closes the path, frees
staging/allocation memory and leaves the directory unchanged.

Candidate metadata is sized by a bounded walk over the declared module lengths.
The normal validator still checks every module in file order, including malformed
tails, before any directory changes. A single module uses one 64-byte stack
candidate and no candidate arena allocation; bundles allocate one entry per
module. For a 256 KiB single-module file this removes 182,336 bytes of temporary
arena storage. A 512-module, 256 KiB bundle uses 32,768 bytes of candidate storage
instead of 182,336. `tests/module_candidates_test.py` checks sizing and malformed
length boundaries with ASan/UBSan; the integration suite runs a maximum-sized
256 KiB program and verifies unload cleanup.

File input storage is page-aligned. Allocation temporarily reserves alignment
headroom, then returns its unused prefix and suffix immediately; only the
rounded file size remains allocated. If fragmentation prevents that reservation,
the reader falls back to its prior unaligned allocation.

After validation, a file whose modules are all new and already match their
planned offsets transfers its input buffer directly into the load group. This
covers single modules and compatible bundles, avoiding a second allocation and
image copy. Other files keep the copy path: programs get page-aligned copies;
data modules use 16-byte alignment within the group. No module becomes visible
before validation and directory reservation succeed. Failed publication frees
the adopted buffer through the same group rollback path.

`tests/module_storage_test.py` checks alignment at every arena offset, immediate
slack reclamation, free-list coalescing and the low-memory fallback with
ASan/UBSan. The integration suite loads a 256 KiB program with only 320 KiB free,
checks that its retained storage is the file size plus link bookkeeping, and
verifies all memory is returned on unlink.

The group's members remain present while any member has an active reference. Nonsticky
members retire at zero links; sticky members retire at logical -1. The entire
group is removed only when every member is released, or when an idle group
is reclaimed under memory/directory pressure. Private initialized data,
pointer fixups and BSS are still allocated separately for each fork. Zombies
retain copied module names/addresses for reporting after shared code is freed.
Directory scans skip freed slots, including module-byte snapshot requests.

Native program entry has a 24-byte execution prefix: branch to entry+24,
a zero reserved word, little-endian u64 magic `Q9A64ABI` and a u64 ABI tag
(currently 0xa647). These bytes are within the module's CRC coverage. Common
header fields retain their standard meanings. Both boot and disk programs
must carry this prefix, so an otherwise valid ARM32, older Q9 or arbitrary ELF
file cannot be mistaken for a current AArch64 program. This is an architecture
and ABI marker, not an authenticity mechanism.

Q$Load/Q$Link return module base and execution entry, or a negative error.
Important load errors include -205 malformed header/file, -206 directory full,
-207 insufficient arena memory, -209 incompatible/busy group, -221 module not
found, -231 duplicate group member, -232 bad CRC, -234 unsupported executable
profile/type, -236 bad header parity, and backend I/O/permission errors.
`tests/module_loading_test.py` exercises real DriveWire files, code/data sharing,
global explicit links, exit/Chain/fault/kill persistence, group lifetime, repeated load/free cycles, malformed-file
rollback, directory capacity, permissions, multi-buffer reads and offline recovery.


The standalone `link`/`unlink` tools accept multiple names, `-?`, `-z` (stdin)
and `-z=file`. `unlink -f` is explicitly unsupported on ARM64. Each successful
unlink releases exactly one explicit reference. Primary process and kernel/device
references cannot be removed by these commands. A utility's
own primary module link keeps its executing code resident through the exit
system call, including `unlink unlink` after an explicit load.


## Named unload and grouped diagnostics

Q$UnLoad may unregister a boot program after releasing its last explicit
reference. Unregistering an already idle boot program requires group zero. Ordinary process exit and Q$UnLink
do not unregister idle boot programs. Boot storage is reserved by the loader
and is not returned to the arena. Referenced programs, pinned system modules
and members of a still-live disk group return E$ModBsy (209) when the caller
has no releasable reference. A name absent from the directory returns E$MNF
(221). A reboot restores the previous boot directory.

Tools render native errors as `%03u:%03u`, splitting the 32-bit value into
16-bit group and number fields. Field widths are minima. Exit statuses and
process IDs remain ordinary numbers; RFM's one-byte statuses represent group
zero and retain their current framing.


## Process identity, priority, ownership and chain

These services define Q9-System behavior for process ID, priority, ownership and
chain, using native register arguments rather than ARM32 parameter blocks. No
execution ABI revision changes: these are additional services.

Q$ID writes a 16-byte `q9a_identity`: PID (u32), priority (u16), queue age
(u16), scheduling constant (i32), owner (u32). Schedule is zero: this port
has no additional per-process scheduling-constant policy. A bad destination
returns E$BPAddr (210). Q$SPrior accepts the entire 0–65535 range, updates
priority and queue age, and lets normal scheduling respond immediately.
Absent/zombie PIDs and attempts by non-superusers to change another owner's
process return E$IPrcID (224). Oversized native arguments return 225.

Owner encodes group in the high 16 bits and user in the low 16 bits. Every
group-zero owner is a superuser, including nonzero user numbers. Q$SUser
allows arbitrary changes by a group-zero caller or a process whose primary
module is owned by group zero. Otherwise it permits changing only to the
primary module's owner; other attempts return E$Permit (164). Module links,
sticky module operations and signal permission checks use the same group-zero
rule. This does not map owners onto the host account used by RFM.

Q$Chain consumes the same request structure as Q$Fork, preserving PID, parent,
children, live owner, directories and process accounting. It closes local paths
at or above path_count and keeps lower slots, including holes and shared
positions. The old primary module is unlinked before resolving/loading the new
one, allowing a nonreentrant disk program to chain to itself. Old private data
and stack are freed. New initialized data/BSS, parameters and entry registers
are prepared using the same code as fork. Zero priority retains the old priority;
a nonzero priority replaces it. Explicit module references remain in the module directory until explicitly
unlinked; Chain and exit do not release them.

Successful chain clears intercept registrations, active intercept contexts,
pending signals, masks and suspended reads. Chain is supported from inside an
intercept. It needs no free process descriptor. Neither success nor failure
returns to the old program; lookup, validation, allocation and invalid-request
errors become process exit statuses collected by the parent.

`tests/module_loading_test.py` drives `probe process` with real disk fixtures:
identity ranges, priority extrema/ownership, primary-owner and group-zero
privileges, non-root restrictions, binary chain parameters, path trimming,
parent/child preservation, full-table chain, active intercept replacement,
nonreentrant disk self-chain, failed-chain exit statuses and arena cleanup.


## User memory allocation

Q$SRqMem/Q$SRtMem use the existing Q9 arena. Requests and returns round upward
to 16 bytes; returned addresses are 16-byte aligned. Q$SRqMem returns the
actual byte count in x1, including for the largest-free-block request
(`0xffffffff`). Allocations are zeroed. Allocation errors are negative in x0
with x1 zero. Zero-sized allocation requests or arguments wider than the native
contract return 225. This port has one uncolored arena: color zero selects it;
nonzero colors return E$NoRAM (237), rather than silently ignoring color.

Each process may hold 64 blocks. Arena exhaustion or a full ownership table
returns E$MemFul (207). Q$SRtMem accepts only a complete owned block at its
base address and rounded size. Interior, partial, foreign, stack/module
and already-returned blocks fail with E$BPAddr (210). Zero-sized returns are
successful no-ops. A request's unrounded count may be used to return
its block. Invalid native return-size widths also produce 210.

Owned blocks are readable/writable syscall buffers, including pathname,
parameter and snapshot buffers. Range checks require the entire range to lie
in one owned region and stop accepting a block once it is returned. Blocks
are not inherited by fork, even by another process with the same owner ID.
All remaining blocks are released at exit or chain. Chain copies its request
and parameters before freeing them. Process memory snapshots and `procs`
include granted user blocks; startup records retain their initial memory size.

Returning a buffer used by a read suspended in an intercept cancels that read
with 210 and resets its SCF state before it can resume against reused memory.
This preserves allocator ownership without retaining stale I/O destinations.
The MMU remains off: syscall checks do not prevent arbitrary direct EL0 reads
or writes. These services are exposed to EL0; trusted kernel modules continue
to use the arena directly and explicitly return their system allocations.

The module-loading integration suite runs `probe memory`: rounding, largest
allocation, unsupported colors, allocation limits, foreign/invalid frees,
syscall boundaries, real RFM reads/writes and exit/chain reclamation. The signal
suite runs `probe memory-console`, returning and reusing a pending read buffer
from an intercept, then verifying fresh input and unchanged replacement bytes.

Shared program ELF files now separate the fixed entry section `.image` from
`.code`, whose inputs retain their natural code/constant alignment. Packaging
combines both immutable sections at their recorded offsets. Module entry stays
0x58 and the native execution ABI is unchanged. This avoids reducing 64-bit
constant-pool alignment to four bytes.


## Scheduler controls

The policy follows Q9-System scheduling behavior and the supported subset of
F_APROC, F_SSPD and F_GETSYS/F_SETSYS. Init's system_priority, min_priority and max_age fields
accept 0–65535. Default policy remains 128/0/0.

A ready task whose priority or age is below min_priority neither runs nor ages.
With max_age zero, eligible ready tasks age up to 65535. With a nonzero
cutoff, priorities above it retain their priority as age and run in strict
higher-priority-first order. Lower/equal priorities age only up to the cutoff
and run when higher-priority tasks are inactive. Equal ages keep circular
selection. Ineligible tasks remain visible and can become eligible through a
priority or policy change. A configuration that excludes every task idles
until some external action makes a task eligible.

Q$GetSys/Q$SetSys expose two native Q9 global selectors: 0x2a for minimum
priority and 0x2c for maximum age, matching the existing Q9 selector names.
Only two-byte accesses are implemented. This is a selected native interface,
not the complete ARM32 system-global memory layout. Unknown offsets, invalid
sizes and oversized values return 225. All callers may read; only group-zero
callers may write (164 otherwise). Changes take effect at the next user return
or scheduling boundary, including immediately parking a now-ineligible caller.
Changing max_age also normalizes existing ready ages to the new policy.

Q$SSpd removes the target from scheduling until activation or a signal. Zero
is a native alias for the caller's PID. Group-zero users may suspend any live
process; other callers may suspend the same owner only. Invalid/zombie targets
and foreign targets return 224. Repeated suspension succeeds without changing
the saved frame. Snapshots report Q9A_SUSPENDED (7); procs displays `h`.

Q$AProc inserts another process into the ready queue, resets its age to its
priority, and ages other eligible ready tasks. Group-zero or same-owner calls
are accepted; foreign calls return 164. Self activation returns 224: the
reference's paired self-F_APROC/F_NPROC system-state convention is not exposed
by this EL0 interface. Invalid/zombie PIDs return 224.

Suspending or activating a blocked sleep ends that sleep. A child wait ends
with PID/status zero and its remaining duration; it does not collect a child.
A blocked read is canceled with 233 (legacy byte reads: -1) and SCF input state
is reset. Family relationships, open paths, memory and intercept frames are
retained. A suspended intercept resumes where it stopped. S_WAKE reactivates a
suspended task; ordinary signals reactivate it for normal queued delivery;
S_KILL still terminates it immediately. Waking a suspended task preserves
its saved general registers and any result from a canceled blocking call.

Validation: scheduler_policy_test.py checks exact eligibility, aging/cutoff
and init bounds; signal_test.py exercises live suspend/reactivate, ownership,
sleep/read/wait cancellation, intercept suspension, signals, minimum gating,
strict priority and policy/priority changes to the current task. Boot validation
includes non-default initial priority and aging fields. System-state preemption,
TH_PREEMPT alarms and general system-global access remain unimplemented.


## Directory creation and file metadata (execution ABI 0xa647)

I$Create and I$MakDir use the following Q9 permissions and host-filesystem behavior.
Both calls take pathname in x0, mode in x1, permissions in x2 and a u32 size in x3. Oversized
permission/size arguments return 225. Create returns a caller path; MakDir
returns zero and allocates no caller path. Relative names use data or execution
directory according to mode bit 4. MakDir fails on SCF/non-multifile devices.

Permissions use read=1, write=2 and execute/search=4, with owner in bits 0–2,
group in bits 4–6 and public in bits 8–10 (mask 0x777). RFM maps these to host
POSIX owner/group/other bits. MakDir sets the directory identity automatically;
Create rejects directory attributes. Other attribute flags are unsupported.
The default helper permission is 0x113: owner read/write, group/public read
(POSIX 0644). Explicit zero requests no permissions. Open paths retain their
granted access after permissions change; later opens check live host permissions.
Guest owner IDs are still not mapped onto host accounts: the server account owns
new files/directories. Full Q9 account-based filesystem security remains a gap.

Mode Q9A_MODE_SIZE (0x2000) applies the initial file size, including zero.
Without it, size is ignored. File contents beyond a truncated EOF are lost;
newly extended bytes read as zero. A read-only Create result may request initial
size; temporary backend write access is not exposed to the caller. For combined
APPEND+SIZE, append begins at the resulting EOF. EXCL refuses existing files
before resizing or changing permissions. Directory allocation estimates/contiguous
allocation are not supported; MakDir rejects the SIZE flag. Without that flag,
its size argument is ignored.

I$SetStt SS.Size (2) and SS.Attr (0x1c) take a u32 scalar in x2. SS.Size
requires a writable path and preserves its logical cursor. SS.Attr maps the
permission fields and accepts directory bit 0x8000 only for a directory; changing
host file type is unsupported. Unknown setters fail without sending payloads.

RFM reuses context MAKDIR 0x13 and SETSTT 0x0c. SS.Size and SS.Attr each
carry a big-endian u32 and return one status byte. No new wire opcodes are
allocated. MAKDIR creates only the requested leaf and returns 218 for an existing
entry; missing parents fail. The canonical Q9-Tools makdir command implements
-p, -x and stdin/file lists. It is installed as the fourteenth disk utility.
The backend briefly uses one free wire handle to apply directory permissions;
that handle is closed before return. No local caller path is consumed.
Creation and its metadata updates are separate host operations; a later metadata
error closes the handle but may leave a created/truncated file or directory.

Rebuild the kernel, boot bundle and all modules for ABI 0xa647. Old 0xa646
modules are rejected so uninitialized x2/x3 registers cannot become permissions
or file sizes. Native IOMan interface is 11 and the RFM interface is 8. The
DriveWire status additions require the matching server. The RFM client
currently rejects these unimplemented setters locally, retaining its framing.

The real DriveWire module suite tests leaf/execution-relative creation, existing
entries, missing parents, a full local path table, host permission bits, initial
size/zero-fill, readonly results, ignored sizes, EXCL and APPEND, scalar setters,
shared makdir options and command unloading. Swift tests cover fragmented
metadata payloads, directory identity, invalid/readonly paths and cursor rules.


## File versus directory deletion

Q9 distinguishes `del` (files) from `deldir` (directories and their contents,
following a Delete/List/Quit prompt). The ARM64 shared deldir command now implements that behavior. It is the fifteenth disk
utility and retains -x, -z and -z=file. -e is accepted but does not overwrite
sectors. A missing/unreadable list is an error. With -z stdin, directory names
and confirmation answers share that input stream; -z=file reads names from the
file and answers from stdin. EOF or Quit stops without deleting further roots.

Native I$Delete accepts read/write selection bits, execution bit 4 and directory
bit 0x80. Without the directory bit, a directory target returns 214, so del cannot
remove even an empty directory. With it, a regular file or directory symlink
returns 214; nonempty directories return 238 (E$DNE). Open targets remain protected
with 253. The low-level directory request removes only empty directories; the
utility walks contents and closes its enumeration path before removing each
parent. On error, it stops and leaves that parent; prior deletions are not rolled
back. These changes use context DELETE 0x15's existing mode byte, with no new
wire opcodes or response framing. Legacy DELETE keeps its former behavior.

Deldir resolves each root to a canonical path using its own temporary working
directory change, restores its directories, and rejects device roots before
prompting or walking. The server independently rejects deletion of device roots.
SS.FD (0x0f) is now exposed through native GetStt: writable buffer x2, requested
length x3 (0–256). Traversal checks the current descriptor as well as child
SS.FDInf records and does not recurse through directory symlinks. A symlink
entry can be unlinked as a file while its target remains untouched.

The legacy directory format has 29-byte name fields. The utility rejects full
fields, malformed/non-ASCII encodings, multi-dot parent components, oversized
paths/list lines and more than 24 traversal levels. Full fields are refused
because they cannot distinguish a valid 29-byte name from a truncated longer
host name. Its stack is 64 KiB; memory and paths are released on failure/exit.
These are explicit port limits, not full long-name support or an atomic snapshot
against concurrent host changes.

The execution ABI stays 0xa647; the internal RFM operations interface is now 11
for pathname/payload-sized queued requests and interrupt-driven completion, retaining typed deletion
and direct descriptor reads. Rebuild the matching kernel,
IOMan and RFM bundle. Existing native 0xa647 program interfaces remain valid.
The module integration suite covers recursive/list/quit behavior, file/directory
type refusal, roots, symlinks, open descendants, list and execution modes,
long/Unicode names, depth bounds, descriptor ranges and command unloading.


## UTC wall clock and RTC

F_TIME (native service 28) takes x0 pointing to a writable 12-byte q9a_time
and x1 zero. The three u32 fields are seconds since 1970-01-01 UTC, packed
ticks (100 Hz in the upper 16 bits, tick within second in the lower 16), and
microseconds within second. Before F_STIME, all three fields are zero without
error. The fallback precision is one 10 ms tick, as allowed by the reference.
Invalid output addresses return 000:210.

F_STIME (native service 29) takes x0 unsigned 32-bit seconds and x1 edition.
Edition 1 ignores x2/x3 and resets the fraction to zero; a nonzero second
sets the RTC if one is configured. Edition 2 takes x2 microseconds (0..999999)
and x3 flags (native SETIME_RTC=1); without that flag it changes software time
only. Fractions round down to the current 10 ms tick. Unsupported editions,
widths, nonzero-time fractions and flags return 000:225 without changing time.
Both editions treat seconds zero as an RTC reload, clear the fraction, and
edition 2 clears SETIME_RTC in the returned flags. Reload without an RTC
returns 000:222. A nonzero time can be set without an RTC. Success returns
zero in x0 and the resulting seconds/usecs in x1/x2. These calls are available
in user state, as in the reference; no additional owner restriction is imposed.

The separate rtvirt system module implements QEMU virt's PL031 RTC at
0x09010000, validates its peripheral IDs and provides read/write operations
through RTC interface ABI 1. It does not enable RTC interrupts. The init
rtc name selects the module; an empty name supports systems without an RTC.
Cold start reads the RTC after starting tkvirt unless B_NOCLOCK (0x04) is set.
The native init profile accepts combinations of compat bits 0, 2 and 3
(values 0, 1, 4, 5, 8, 9, 12 or 13). Missing configured modules or
invalid operations fail clock initialization. Once initialized, software time
advances from scheduler ticks; setting it never rewinds uptime or wait deadlines.
The unsigned 32-bit seconds field follows the reference and wraps in 2106.

The shared Q9-Tools date command is disk-backed. Its ARM64 time()/gmtime()/
localtime() adapters use F_TIME and Gregorian UTC conversion adapted from
Q9's existing date arithmetic. Local timezone/DST configuration, calendar
conversion syscalls, time adjustment and absolute alarms remain unimplemented.
No ARM32 time ABI compatibility is implied.

Hardware references: [QEMU virt map](https://github.com/qemu/qemu/blob/master/hw/arm/virt.c)
and [PL031 implementation](https://github.com/qemu/qemu/blob/master/hw/rtc/pl031.c).
Validation: tests/time_test.py covers fixed RTC boot, manual/no-RTC operation,
software-only changes, hardware reload/update, monotonic sleeps, time formats,
leap/century boundaries, 2038 and UINT32_MAX through the shared date command.


## Optional virt identity map for Linux/KVM hosts

Q9A_MMU=identity enables normal WBWA, inner-shareable RAM at 0x40000000
and privileged Device-nGnRnE MMIO below it. Boot module images are read-only
at EL0/EL1 so EL1 callbacks remain executable: ARM treats EL0-writable memory
as privileged execute-never. The rest of the first 16 MiB (device tree, loader,
kernel code/data, raw stream) uses privileged mappings. The usable RAM ranges
from the boot environment are mapped EL0 writable in 2-MiB blocks and support
disk program execution; the loader trims them to whole blocks below 4 GiB, and
addresses outside them stay unmapped.
The shared arena is not separated by process; software syscall buffer validation
remains necessary. The map follows the RAM size selected with QEMU's `-m`.

This mode fixes virtio ring corruption reproduced on the Pi 400's real
Cortex-A72 KVM host; the old MMU-off map remains the default for existing
software-emulator configurations. The linker pads the kernel's file/CRC to
the page-aligned BSS boundary when translation tables are included. No public
execution ABI change is required. See pi400/README.md and the repeatable
SSH/KVM hardware test. This does not provide native BCM2711 device support.

### Sticky module lifetime

Header attribute `MA_GHOST` (attribute byte bit 6) retains a module at zero
links after its last active reference is released. An extra privileged unlink
reduces its logical count to -1. For concatenated groups, every member must be
released before the allocation can be returned; `mdir` reports signed counts.
Relinking a member with logical count -1 temporarily raises its displayed count
while preserving the group's outstanding release.

`Q9A_LOAD_STICKY` (0x200 in Q$Load's mode argument) requests sticky residency
for all successfully loaded/reused members. This native extension requires group
zero. The shared `load -s` command passes it through `q9_load_resident`.
The effective attribute is stored in directory metadata and reported by Q$Module;
source files and validated module bytes, including their CRCs, are unchanged.

On arena allocation failure or directory exhaustion, the kernel can reclaim an
entire disk-loaded group whose active references are all zero. Candidate groups
being reused by an in-progress load are pinned. A busy member protects its whole
group. Boot-module storage remains reserved and cannot be reclaimed as arena RAM.
`B_GHOST` (init compat bit 0) ignores sticky retention, including `load -s`.

Validation: `tests/module_loading_test.py` checks header and command attributes,
zero/-1 counts, relinking, data modules, address/name unlink, permission checks,
group lifetime, memory pressure and directory pressure. Set `Q9A_STICKY_IGNORE=1`
to exercise `B_GHOST`; `Q9A_STICKY_ONLY=1` runs only sticky scenarios.

### Expandable module directory

The ARM64 adapter continues to use Q9's shared module-directory implementation.
When more slots are needed, it allocates a larger entry array and sticky/explicit-reference
bookkeeping together, preserves indexes, rebases primary process pointers and
then releases the old allocation. Explicit reference counts live alongside the
entries and impose no separate 64-module limit or per-process resource records.
Load candidates are allocated according to validated file-size bounds rather than
using a fixed stack array. Reused candidate groups remain pinned during reclaim
and resizing. A failed table allocation preserves the previous table and pointers.
Group storage is allocated before table expansion to avoid enlarging the directory
when the group itself cannot fit in memory.

`mdir` streams entries through `q9_module_entry` instead of copying into its former
256-entry ARM64 buffer. `_os_get_moddir` remains available for callers with their
own sized buffers. Tables retain expanded storage for reuse; available arena memory
and the per-file size limit still constrain loading. Compatibility bit `B_EXPTBL`
keeps the initial directory capacity and returns E$DirFul when reclaim cannot free
enough slots.

Validation: `tests/module_table_test.py` checks allocation failure and relocation
with ASan/UBSan. `tests/module_loading_test.py` loads over 400 modules while keeping
primary references, explicit links and sticky debits alive across
resizing, verifies listings beyond 256 entries, then unlinks/reclaims the groups.
Set `Q9A_MODULE_FIXED=1` for a fixed-capacity rejection/rollback test.

## Interrupt-driven remote I/O

IOMan copies each remote request into an arena-owned job, identified by a
process-local service token. RFM serializes jobs in a FIFO and runs the existing
wire transactions on one private 16 KiB worker stack. A transport wait yields
the worker; virtio completion interrupts resume it. Timer interrupts enforce
the descriptor timeout. Other processes remain schedulable throughout a wait.

The requesting process sleeps in the reading queue. Its saved SVC is retried
with the same token to collect the result without retransmitting the
request. File acquisition for Load, Fork and Chain retains its stage and
private buffers across waits; Chain preserves the old image until acquisition
completes. Pending operations own no user-buffer pointers.

Queued cancellation removes only that job. Active cancellation or timeout
retires the untagged byte stream until reboot. Exit closes are deferred in a
fixed cleanup job, so process teardown does not wait on the host or allocate
cleanup storage. The DriveWire protocol and native program execution ABI
remain unchanged. Rebuild kernel, IOMan/SCF, RFM and DWIO together.

RFM job storage uses one allocation for an 88-byte header, an optional payload
and an optional NUL-terminated pathname. Requests without a pathname reserve
96 arena bytes for the header, down from 336 with the fixed pathname field
and 4,416 with both fixed buffers. Open, delete and mkdir append only
the actual pathname length plus its terminator (at most 256 bytes). Requests
without names hold a null name pointer. Overlong names are rejected before
allocation. Retried requests retain the owned copy.

Reads and writes append the requested byte count; descriptor requests append
at most 256 bytes. A maximum 4,096-byte transfer uses 4,192 rounded bytes.
Completion and cancellation release the complete block. The fixed exit-close
job has neither pathname nor payload storage. `tests/remote_job_test.py` verifies
allocation sizes, pathname boundaries and copies, copied write data, short reads,
cancellation and allocation failure with ASan/UBSan.

IOMan's private process descriptors now reference sized immutable directory
strings. Children share data/execution names by reference count; changing a
directory replaces only the caller's reference. Pending ChgDir storage exists
only for the operation and is released on failure, cancellation or exit.
Directory snapshots keep their existing two 256-byte, zero-filled fields;
the program ABI and pathname limit are unchanged. The adapter process record
shrinks from 856 to 120 bytes, or 864 to 128 arena bytes.

Ready queues retain age ordering and FIFO among equal ages. Insertion directly
appends when the tail's age is at least the incoming age. Under the default
zero minimum/maximum policy, saturating aging preserves this ordering, so
make_ready omits a redundant reorder pass. Configured minimum/capped policies
keep it. Scheduler behavior and program interfaces are unchanged.


### Q9 SS_RENAME extension (0x5139)

`I$SetStt` takes an open directory path in x0, SS_RENAME in x1, a pointer to
`struct q9a_rename` in x2 and its exact 128-byte size in x3. The structure holds
two NUL-terminated 64-byte leaf names. IOMan copies this input into the owned
file-manager job. fatfm renames a closed regular file within that directory,
refusing overwrite, open source files, directory sources and path traversal.
Success returns zero; unsupported managers return their unsupported-status error.

### Descriptor-owned Pi console dependencies (native I/O ABI 16)

IOMan opens the device descriptor and attaches its named manager and driver.
The character driver receives the resident descriptor view and generic module
acquisition and quiescence services. IOMan does not interpret the Pi console's
input, output, mirror or control bindings. `scpicns` reads those extensions,
acquires and starts the auxiliary modules, owns their instances, and provides
byte I/O and control callbacks. It also selects which instances remain active
until a RAM-update handoff. Rebuild the kernel, IOMan, SCF and character drivers
together for this ABI change.

## Native user-process debugger

`Q9A_DEBUG` (0xf8) takes x0 pointing to `q9a_debug_request` and x1 equal to
its exact structure size. `debug_abi.h` defines the versioned native ARM64
interface; it does not claim compatibility with other Q9-System ports. Launch
copies the bounded pathname/parameter data and creates a child stopped at
entry, before it can execute. Disk loads use the normal asynchronous loader
and retry path. Status returns the saved EL0 registers and target memory bounds.

All requests require that the target belongs to this debugger and is its child,
with the usual owner/superuser check. Register and memory edits require a stop.
PC must remain in the primary module's code; SP must be aligned inside the
private stack. PSTATE is never writable through the API. Memory transfers are
bounded to 4096 bytes and validated on both sides; writes can reach only the
target's private data, stack and owned allocations, never shared text or kernel
memory. Clearing/changing hardware breakpoints also requires a stop.

On every exception return the kernel restores DBGBVR/DBGBCR slots for only the
selected debug target, with EL0-only matching. Other contexts have those slots
disabled. MDSCR/SS controls single-step; breakpoint step-over temporarily disables
matching, executes one instruction, then restores breakpoints. Lower-EL debug
exceptions stop only the debug target. Other EL0 faults stop for inspection with
PC/ESR/FAR, while ordinary non-debugged faults retain their existing behavior.
A step across a blocking syscall stops after completion, before the next user
instruction. Pauses preserve the prior waiting/I/O state for continuation.

Signals remain queued during a stop; kill still ends the target. Ordinary
activation cannot bypass a debug stop. On debugger death the kernel terminates
its remaining targets, preventing stranded suspended processes. The utility
reaps target exit status through the ordinary wait service.

Verify with `python3 tests/debug_test.py`: real QEMU breakpoints and steps,
blocking SVC completion, unchanged shared text, another instance of the same
module, target ownership, rejected ranges/register edits, pending signals,
fault inspection, pause/continue, and debugger-death cleanup.

### System path reports

`Q9A_PATH_REPORT` (0xFA) takes a number in x0, a writable
`struct q9a_path_info` in x1, a query in x2 and an owner cursor in x3.
A positive return gives the system path number, zero ends enumeration
and a negative result reports an OS error. Only positive results fill
the record. Use zero for x3 except when paging through owners.

| Query | Input number | Result |
| --- | --- | --- |
| Q9A_PATH_NEXT | Previous system path, initially zero | Next open system path |
| Q9A_PATH_LOCAL | Local path in the calling process | Corresponding system path |
| Q9A_PATH_DETAIL | Open system path | Next PID greater than x3, its local path bit mask and program name, plus SCF options when applicable |

The reference count includes inherited and duplicated paths. Each
record is sampled during one call. A released system path number can be
reused. Reports do not pin a path or copy process buffers, input data or
kernel addresses. A stale number can return error 201.

### Device enumeration

`Q9A_DEVICE` (0xF9) takes a directory cursor in x0 and a writable
`struct q9a_device_info` in x1. Start at zero. A positive return value
is the next cursor and supplies one descriptor record. Zero means end
of enumeration. A negative result reports an OS error. Each call samples
one entry. The directory may change between calls.

IOMan reads the descriptor names and counts system paths routed to the
device, references to those paths, and explicit attachments. A registered
backend sets active even with no open paths. Selector descriptors are
marked separately. Enumeration does not open devices, allocate instances
or expose kernel addresses. Aliases without a descriptor have no separate
row.

### In-memory device descriptors (native I/O ABI 23)

Rebuild the kernel and I/O modules together. Only an installed selector
can request a new descriptor. IOMan reports error 221 when descriptor
lookup fails. It never derives a selector name from a numeric suffix.

The driver chooses the instance name and port. The kernel's
`create_descriptor` callback copies the template options and bindings,
clears the selector fields, sets the name and port, and seals the module
with header parity and CRC-24. The module directory owns the allocation.
Each attachment takes one link and releases it on termination. The
descriptor remains resident at zero links until reboot. Subsequent named
opens and selector requests reuse the same module.
SCF initializes paths from the registered descriptor.

### Canvas mouse

Use I$GetStt with `Q9A_SS_CANVAS_MOUSE` (0x4d43), a pointer to
`struct q9a_canvas_mouse` in x2 and its size in x3. CGFX exposes this
as `CGfxCanvasMouse`. When `inside` is set, x and y are 320×200 canvas
coordinates, independent of the window size. Frames, letterboxing,
obscured pixels and window drags do not count as canvas hits. Read
`buttons` for current state. Save the initial `sequence` and compare
it on subsequent reads. Each left press on the canvas increments it
and stores the latest `press_x` and `press_y` even after release.

### Dynamic GP buffers (native I/O ABI 22)

Rebuild the kernel, IOMan, SCF, WINMAN, console drivers and gplist together.
The device environment supplies zeroed system allocation and matching
release callbacks. WINMAN uses one allocation per descriptor and payload.

I$GetStt Q9A_SS_GPLIST takes a writable, 8-byte aligned q9a_gp_list.
Initialize cursor to zero. Read count entries and repeat with the returned
cursor until it is zero. Each page has up to 32 entries. The cursor tracks
keys, so concurrent changes may appear between pages. Used counts payload
capacity in bytes including incomplete uploads.

Q9A_SS_GPGROUP (0x4747) takes a writable uint32_t and returns an unused
application group for the current foreground window session. The group
is released on session change or window termination. Ordinary allocations
remain shared until KilBuf. Applications should still free scratch buffers
on normal exit. The shared namespace offers no access control.

### SCF attachment lifetime (native I/O ABI 21)

Rebuild IOMan, SCF, the kernel and drivers together. A logical driver may
register a termination callback through the device environment. IOMan
unregisters the idle backend, calls the hook and releases the instance and
module links. The diagnostic console has a permanent system reference.

I$Attach accepts a name with or without the leading slash. Modes 0–3 add
one explicit reference that survives process exit. Mode 0x100 looks up
an existing explicit reference without changing the count. Mode 0x200
ensures at least one reference. I$Detach removes one explicit reference.
Inherited and duplicated paths independently keep the device alive.

### Logical console instances and foreground sessions (native I/O ABI 20)

Rebuild the kernel, IOMan, SCF and device drivers together. A selector can
return a validated candidate index or request an in-memory instance using
its own descriptor, with a new device name and port. Availability returns
a positive value for a free candidate, zero for a busy one and a negative
value for a missing descriptor. IOMan owns attachments and path references.

A console can register a session callback during attachment. IOMan supplies
the newest process that inherited the console on path zero and still has
it there, its generation, borrowed module name and audio gain. A session
can return a new gain or request S_QUIT for the matching foreground job.
The application interface and on-disk descriptor format are unchanged.

### Window status snapshots (introduced in native I/O ABI 19)

The optional get_status callback extends q9a_char_ops. Rebuild IOMan,
SCF and character drivers together. SCF handles path options locally and
delegates other buffered requests to the driver. IOMan verifies the callback
lies inside the driver image. I$GetStt accepts Q9A_SS_GPLIST (0x4750)
and Q9A_SS_MOUSE (0x4d53) on window paths. Supply the aligned writable
address of a q9a_gp_list or q9a_mouse_state in x2 and its exact size
in x3. A successful call returns zero. The layouts in abi.h contain no
pointers. Wheel counts wrap modulo 2^32.
Window numbers are one-based, or zero outside a window.

### Batched console output (introduced in native I/O ABI 18)

The internal `q9a_char_ops` table appends an optional `write_span` callback.
Rebuild IOMan, SCF and character drivers together. The application ABI,
device descriptors and SCF path options are unchanged. IOMan validates a
non-null callback against the driver image before handing it to SCF.

The callback consumes every byte synchronously and retains no pointer.
A raw I$Write forwards its nonempty buffer directly. I$WritLn applies the
existing case, end-of-record, auto-LF and padding rules before sending at
most 1024 output bytes per call. SCF flushes all pending bytes before returning
the input count. Keyboard echo, diagnostics and devices without a span callback
use the required byte callback.

Pi HDMI windows forward spans to WINMAN via Q9D_WRITE_SPAN. The window
manager combines changed text cells by row and flushes on completion or
before display changes that affect coordinates or rendering. Graphics blocks
consume runs of pixels, with presentation still controlled by the caller.
Serial terminals continue to use byte output.

### PIPEMAN and shell pipelines (native I/O ABI 17)

`pipeman.mod` and the `/pipe` descriptor expose CPU-independent in-memory FIFOs
through ordinary IOMan paths. No new kernel pipe syscall is introduced. See
`manager/pipe/README.md` for names, lifetime, supported status calls and tests.
The descriptor uses LP64 dd_com kind 2/class 3, no driver or port, extension
version 1/size 72 and a u32 buffer capacity at extension offset 48; other reserved
fields must be zero. Names and offsets are module-relative and validated.

IOMan retains an endpoint reference for every inherited or duplicated local
path. Its backend uses owned, token-tagged jobs for blocking transfers; ready
jobs use the existing suspended-I/O retry path. Exit and cancellation detach jobs
before releasing paths or allocations. IOMan dependency ABI 17 adds a signal
callback for deferred SS_SSig notifications; notification delivery occurs after
the manager finishes polling, so a signal handler may safely cancel pending I/O.

`q9sh` supports `producer ! consumer` and `producer | consumer`, up to eight
external-command stages, including per-stage redirection and background jobs.
Only standard paths are inherited by stages. The shell closes its construction
references after spawning all children and waits only after the whole pipeline
is running. Built-ins cannot be pipeline stages; setup failure restores standard
paths, closes temporary references, terminates started children and reaps them.
