# OS-9/ARM parity

The target is documented OS-9 service behavior on native AArch64. ARM32
binary compatibility is a separate concern: the current execution ABI uses
64-bit pointers and native register arguments. Raspberry Pi work is deferred.

Reference: Microware OS-9 Technical Manual, Chapter 5 and Appendix B, plus
the OS-9 I/O Technical Manual. Local reference copies are under
`build/reference`; they are not shipped with this repository. This is an
initial gap review, not certification of every documented service.

## Current baseline

Portable module headers, CRC, init configuration, private process data,
preemptive scheduling, reusable PIDs after collection, fork/wait/exit,
signal intercepts, sleep, module links and disk loading are implemented.
Native IOMan and SCF support standard paths, inheritance, duplication,
redirection and basic terminal options. RFM provides host-backed file I/O.
These are subsets; ABI.md records exact supported behavior and limits.

The latest correction makes named unload distinguish absent modules (221)
from protected/busy modules (209), permits unregistering idle boot commands,
and displays errors using group:number notation. Unregistered boot images
retain their reserved storage. Disk group allocations are reclaimed.

F_ID, F_SPRIOR, F_SUSER and F_CHAIN now have native implementations, tested
against the reference's ownership and lifecycle rules. Chain preserves the
process descriptor and never returns; errors reach its parent as exit status.
Identity reports a zero scheduling constant because the scheduler has no
additional per-process constant policy. See ABI.md for arguments and limits.

F_SRQMEM/F_SRTMEM now provide tracked user allocations, 16-byte rounding,
largest-block requests, owned syscall buffers and exit/chain cleanup. This
port currently has one uncolored arena and a 64-block limit per process.
Pending reads are canceled if an intercept returns their buffer.

F_SSPD/F_APROC and init/runtime minimum-priority/maximum-age policy now
work. Tests cover eligibility, capped aging, strict priority, suspended
intercepts, blocked operations, signals and owner permissions. GetSys/SetSys
currently expose only the two scheduler fields. System-state preemption,
TH_PREEMPT alarms and general global-variable access remain gaps.

I_MAKDIR and creation permissions/initial size now work through existing
DriveWire operations. Shared makdir is disk-backed. The native ABI is now
0xa647 because Create receives explicit permission/size arguments. Host
account mapping and persistent remote directory identity remain incomplete.

File and directory deletion are now distinct. Shared ARM64 deldir implements
recursive Delete/List/Quit behavior; roots, symlink traversal, open descendants
and unrepresentable legacy names are refused. Direct SS.FD reads are available.
Long-name/depth limits and host identity/account mapping remain incomplete.

q9sh now uses I_READLN with SCF editing/serialization. F_WAITID supports
child wait, exit-signal registration and release; the shell uses this for
background completion. SCF logical-unit interrupt/quit characters terminate
reads with EOS_BSIG and deliver signals. Threads, daemon notifications and
full terminal option/flow-control support remain gaps.

Module entries expand beyond 64 slots with sparse per-process link resources;
ARM64 mdir streams listings beyond its previous 256-entry buffer. Tests keep more
than 400 modules resident across resizing and verify sticky/group cleanup.

Process descriptors and IOMan per-process path records now come from the system
arena. The kernel PID index starts at `m_procs`, expands when full, and honors
`B_EXPTBL` when expansion is disabled. Ready processes use age-ordered linked
queues; sleep/wait queues are deadline-ordered, with separate pending-read and
zombie queues. Tests cover growth beyond 16 processes, repeated cleanup, PID
reuse, fixed-table compatibility and randomized queue invariants.

Remote-write batching now uses one virtio TX submission for the existing header
and payload and supports 4096-byte writes. RX consumes contiguous spans. The wire
protocol is unchanged; driver-owned copies protect timed-out transfers. Remote
transactions still busy-poll with IRQs masked, so asynchronous I/O remains an
important scheduling/latency gap.

## Implementation order

| Priority | Area | Missing or divergent behavior | Completion evidence |
|---|---|---|---|
| 1 | File operations | I_MAKDIR, create metadata, SS.Attr/SS.Size and typed deletion/recursive deldir are implemented. Remaining: remote directories use pathnames and RFM uses host accounts rather than OS-9 identities. | End-to-end create/directory/permission tests and documented backend limits. |
| 2 | Events | F_EVENT and event/semaphore operations absent; init event count must be zero. | Named lifecycle, ownership, blocking/wake, timeout and signal-interruption tests. |
| 3 | Time | F_TIME/F_STIME, rtvirt PL031 RTC and shared UTC date are implemented. Remaining: timezone/DST configuration, time adjustment, calendar services and absolute alarms. | Fixed-RTC boot, manual/no-clock cases, software/RTC updates, monotonic sleeps and calendar boundary tests. |
| 4 | Module lifecycle | Sticky header/command attributes, zero-link caching and idle-group reclaim are implemented. Dependency tables, revision replacement, stream loading and disk-loaded system modules remain absent. Mixed groups with an already resident first member are rejected. | Reference-driven lifetime/rollback tests; explicit privileged-module attachment policy. |
| 5 | System facilities | General device mounting, accounting, extension/cache lists and general table expansion absent. Process descriptors, PID indexes and module entries now grow dynamically; system-path capacity remains fixed. | Facility-specific tests and updated init validation. |
| 6 | Memory protection | MMU-off default; optional virt identity map provides cacheable RAM for KVM. Shared user arena still lacks per-process hardware isolation. | Per-process address spaces, immutable code mappings and fault isolation tests. |
| 7 | Shell/tool coverage | Bootstrap shell lacks pipes, command lists, environment expansion and scripts; many shared tools remain unported. | Compare documented shell behavior and port canonical Q9-Tools sources with integration tests. |

## Compatibility rules

Use existing Q9 services and shared components where possible. Check each
service against the reference before choosing errors, ownership rules and
blocking semantics. Add native interfaces without claiming ARM32 binary
compatibility. Preserve the existing DriveWire read/write opcodes and their
status replies. Distinguish implemented behavior, deliberate native ABI
choices and unfinished features in ABI.md.
