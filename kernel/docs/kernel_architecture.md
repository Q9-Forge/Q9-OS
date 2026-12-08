# Q9 kernel architecture and internal ABI

German version: [kernel_architecture_de.md](kernel_architecture_de.md)

Status: draft 0.1 for review. **MUST**, **MUST NOT**, **SHOULD** and **MAY** are normative;
**open** marks matters still to be decided.

## 1. Purpose

This document fixes the internal boundary between a shared C core (`kernel_common/`), the
external interfaces of the Q9-System (ABI adapters) and the CPU and platform ports. It does not
describe the external ABI itself: service numbers, registers, call blocks, error numbers and
module formats stay in the ABI adapters.

Goals: a mostly portable C core; compatibility of services and modules through adapters;
small targets without MMU as well as larger protected ones; clear limits for assembly,
hardware and diagnostics.

## 2. Reference per target

| Target | Reference | State |
|---|---|---|
| 68k | behaviour of the 68k kernel (`kernel_68k/`) and the Q9 interface documents | main reference |
| x86 | interface of `kernel_x86/` (call blocks, editions) | second reference |
| 6809 | level and service set to be chosen | open |

Every compatibility statement is marked **verified**, **documented**, **probable** or **open**.

## 3. Independent configuration axes

CPU, platform, external ABI, kernel profile (Development/Atomic), allocator (standard/buddy),
MMU backend (flat/hardware) and MMU policy (`default`/`off`/`auto`/`required`) are independent.
Atomic does not imply buddy; Development does not imply a hardware MMU. Build options:
`Q9M_KERNEL_VARIANT=development|atomic` and a separate allocator option.

## 4. Layers

- **Common** owns object lifetimes, scheduling policy, waits, module directory, memory objects,
  internal errors, time conversion, queues, references and optional diagnostic events. It MUST
  NOT touch target registers, fixed addresses of the system globals, page table formats,
  interrupt controllers or external service numbers.
- **ABI adapter**: checks and translates external calls, user data, results and errors. Module
  format parsers and loaders belong here.
- **CPU port**: interrupt state, context switch, atomic operations, barriers, fault entry, user
  copies, address-space activation, cache and TLB operations.
- **Platform port**: loader-side RAM discovery, timers, interrupt controllers, early console, boot parameters,
  DMA limits, device acknowledgement.

## 5. Types and errors

The first implementation supports 32-bit targets without depending on the width of `long` or
of pointers on the host. Virtual and physical addresses, module offsets, sizes, ticks, object
IDs and `q9_status_t` are separate types; widths are checked at compile time. Stored formats
use explicit endian-safe readers and writers; Common pointers are never stored as physical,
module or user addresses.

Common returns `Q9_OK` or internal `Q9_ERR_*` values from a target-neutral status space. Each
ABI adapter maps them explicitly to the external error numbers. The first set covers invalid
argument or address, memory or resource shortage, not found, exists, busy, permission,
unsupported, timeout, interrupted, corrupt, would block and unknown service.

## 6. Objects and ownership

A process owns credentials, address space, module references, process status and shared
paths. A thread belongs to one process and owns CPU context, stacks, scheduling state and the
reason it waits. Further objects: address spaces, module references, paths, wait objects,
timers and alarms, synchronisation objects, IRQ registrations.

Process resources are released exactly once, at process exit; a thread exit releases only
what the thread owns. Process states: `CREATING`, `RUNNING`, `EXITING`, `ZOMBIE`, `DEAD`.
Thread states: `NEW`, `READY`, `RUNNING`, `BLOCKED`, `SLEEPING`, `STOPPED`, `EXITING`,
`ZOMBIE`, `IDLE`.

The scheduler schedules threads. A 68k process maps to one process with one main thread.
Ownership of signals, waits, exit and paths in processes with several threads is **open**.

## 7. Context and locking

Version one is a preemptive uniprocessor kernel. Every internal function names the contexts it
may run in: `BOOT`, `THREAD`, `SYSCALL`, `IRQ`, `FAULT` or `PANIC`. IRQ code does not sleep and
does not use ordinary allocation. Interrupt guards restore the previous state and nest.
Critical sections neither block nor switch context.

Until a complete lock order exists: no allocation under scheduler or IRQ protection; no waiting
while holding an object lock; only one object lock without a documented rank; wake-ups only
through the scheduler interface.

## 8. Scheduler

Common owns ready and wait queues, priorities, aging, time slices, yield, block and wake-up.
The port supplies ticks, interrupt protection and the physical context switch.

Blocking affects only the calling thread. An idle thread always exists. IRQ code may make a
thread ready but does not sleep. State and queue membership change atomically. A process exit
ends its threads before process resources are released. External priorities are translated.
Priority ranges, aging, priority inheritance, time slices and hard real-time bounds are
**open**; the verified 68k behaviour is the first reference.

## 9. Service boundary

Common has its own service name space. The CPU entry saves a complete frame; the ABI adapter
selects the service, checks privilege, sizes, overflow and user ranges, builds typed
arguments, calls Common, maps results and errors and lets the port restore the context.

A trap frame pointer is never stored in a long-lived object. Blocked calls resume from a
saved thread context defined by the port. Q9 extensions offer version and capability queries
and are checked for collisions per ABI. The debug control service of the 68k kernel
(`Q9DBG_CALLCODE`, `0x7F`) exists only in the 68k Development kernel; an x86 number is chosen
after a collision check.

## 10. Allocator

Common offers a replaceable allocate/free/query interface. The standard allocator (16-byte
granularity) stays the default. Buddy allocation is independent of the profile, optional and
not implemented; it comes only if measurements of latency, fragmentation and peak memory call
for it. Still to define for the arena: merging and fragmentation policy, behaviour for zero,
overflow and alignment, rules during boot and at run time, statistics, IRQ contract. Ordinary
allocation is forbidden in IRQ context.

## 11. MMU and address spaces

The MMU is optional. Common owns the meaning of address spaces and rights; the port implements
tables or segments and reports its capabilities (separate spaces, R/W/X, user/kernel,
granularity, invalidation, faults, cache synchronisation). Port operations: create, destroy,
activate, map, unmap, protect, plus user copies.

Flat targets may share one address-space object; user copies still check null, overflow and
RAM limits. Policies: `default`, `off`, `auto`, `required`. `required` MUST stop the boot when
a required capability is missing and never fall back to flat mode silently. For every
protection service the behaviour without MMU is still to be defined.

## 12. Q9 extension of the init module

The 68k kernel recognises an optional 64-byte extension of the init module, found through the
extension offset and size fields of the module header. Init modules without it stay valid.

| Offset | Size | Field | State |
|---|---:|---|---|
| `+0x00` | 4 | signature `Q9IE` | implemented |
| `+0x04` | 2 | version 1 | implemented |
| `+0x06` | 2 | flags, reserved | reserved |
| `+0x08` | 4 | number of CPUs; 0 means one | implemented |
| `+0x0C` | 1 | MMU policy: 0 default, 1 off, 2 auto, 3 required | proposed |
| `+0x0D` | 3 | reserved, zero | proposed |
| `+0x10` | 4 | required MMU capability bits | proposed |
| `+0x14` | 44 | reserved, zero | room for version 1 |

Fields wider than a byte are big-endian on 68k and are bounds-checked. An incompatible layout
gets a new version. Unknown optional fields are ignored; unknown required capabilities stop
the boot cleanly.

## 13. Modules and loaders

6809, 68k and x86 keep separate parsers and loaders that produce neutral metadata. Every parser
checks sync bytes, minimum header, bounds, offset arithmetic, parity and CRC, names, relocation
and initialisation lists and target requirements. Common manages references and lifetime and
never reads a foreign header through a native cast.

## 14. I/O boundary

The first step keeps the existing I/O manager interface on 68k. Common may manage the lifetime,
references and waits of paths, but assumes neither 68k I/O registers nor x86 call blocks. Q9
file managers sit behind an internal I/O interface; non-reentrant file managers are
serialised. The final boundary between Common, I/O manager and file managers is **open**.

## 15. CPU port contract

Interrupt save and restore, idle and halt, context setup and switch, monotonic time, user
copies, memory barriers, instruction synchronisation and optional MMU operations. Context
structures are opaque outside the port; only the port knows register order, exception frames,
stack alignment and return instructions.

## 16. Interrupts, faults and time

IRQ handlers return "not handled", "handled" or "reschedule". Vectors and acknowledgement are
platform details. Ticks are monotonic; calendar time is separate; timeout arithmetic handles
wrap-around. Faults are normalised to cause, access, address and thread; the ABI adapter maps
them to signals, process errors or debugger entry. A kernel fault that cannot be recovered
enters panic.

## 17. Development, Atomic and logging

Development keeps service and internal tracing, filters, ring buffer and the private control
service. The 12-byte big-endian trace header of the 68k kernel stays compatible. Atomic
contains no trace hooks on hot paths, no unused trace storage and no Development dispatch; the
control service returns `QErr$UnkSvc` there. Logging never changes results, never allocates
normally and never blocks on fatal paths.

| Area | Development | Atomic |
|---|---|---|
| Kernel services | full | same behaviour for regular services |
| Logging, trace | control service, filters, ring buffer, hooks | absent |
| Debug and protection | as far as ABI and hardware allow | only what the target promises |
| Aim | diagnosis and development | small, fast run-time kernel |

## 18. Boot and failure

Boot phases: CPU entry, platform and RAM discovery, module and init checks, capability and MMU
policy choice, allocator, objects and backend, idle, system and first user thread, then timer,
interrupts and scheduler. Every phase has a clear status and an early diagnostic path without
allocation.

User errors return an error; recoverable process faults signal or end the process; resource
failures leave no half-built object; corrupt kernel state panics; a missing `required`
capability stops the boot cleanly.

### 18.1 Loader-owned RAM discovery (all ports)

Every port MUST obtain its initial free RAM blocks from its boot loader. The loader owns
platform-specific discovery and safe validation, loads Q9Boot, and subtracts all occupied
regions before entering the kernel. Firmware maps, hardware configuration and bounded RAM
probes are discovery mechanisms; probing arbitrary addresses is forbidden. Physical aliases
MUST NOT be counted twice.

The handoff MUST be versioned and bounded, with explicit record sizes and a block count.
Each block describes its physical base, byte length, access capabilities and lifetime:
free on entry or reclaimable after a defined handoff milestone. Capabilities distinguish
ordinary byte-addressable RAM from instruction-only or otherwise restricted memory; DMA
constraints belong in the platform capability description. Address representation MUST cover
the target physical address space without depending on host pointer or long width.

Free blocks MUST exclude firmware/device reservations, loaded kernel and boot modules,
active stacks, page tables and live handoff storage. The loader MUST preserve its handoff
until the kernel has copied or consumed it. Reclaimable storage MUST NOT enter the allocator
while execution or live references still depend on it.

The kernel validates bounds, overflow, alignment, overlapping blocks and supported
capabilities, then initializes its allocator from the supplied blocks. It MUST NOT probe
for additional RAM or silently fall back to a board-specific fixed map. The common validation
and reservation rules SHOULD have one shared implementation; discovery remains loader-specific.

The shared byte-encoded v1 format and validator are defined in
`kernel_common/boot_memory.h`; see `kernel_common/README.md` for field offsets
and port adapters. x86 normalizes Multiboot before KernelMain; ARM64 uses boot
environment ABI 2; ESP32 reads RBF Q9Boot and constructs the map before kernel
entry. The 68k legacy-ROM compatibility stage runs before CInit and is still
packaged with the kernel. Firmware discovery remains specific to the loader.

## 19. Resource limits

Limits for processes, threads, paths, modules, events, alarms and IRQs are explicit. Small
targets may use fixed tables; growable configurations still have maxima and a defined failure.
No growth in IRQ context; init values are checked for range and overflow.

## 20. Conformance and order of work

A conforming port keeps target registers and service numbers out of Common, reads formats
endian- and bounds-safe, maps every external call to adapter, service and error, keeps the
required contexts, changes wait states atomically, honours MMU policies, has Development
diagnostics and none in Atomic, leaves no half-built objects on corruption or shortage, keeps
68k bootable and finally builds and boots the x86 kernel.

Order:

1. Common types, status values, opaque objects.
2. Port header around the existing 68k routines.
3. Service and error matrix across the ABIs.
4. Neutral module metadata and parser boundaries.
5. Common helpers with low risk.
6. Final process/thread and lock decisions.
7. Scheduler and waits into Common.
8. MMU policy of the init module.
9. x86 adapter and port.
10. Further CPUs, buddy allocator, perhaps SMP.

## 21. Open decisions

| Prio | Decision | Starting point |
|---|---|---|
| P0 | Process and thread model | Section 6; ownership of signals, waits and exit per service |
| P0 | Concurrency and locks | uniprocessor first; context, lock order and blocking per function |
| P0 | Internal service, type and error ABI | fixed-width types, internal errors, mapping only in the adapter |
| P0 | Service and extension name space | numbers per ABI; versioned Q9 extensions with collision check |
| P0 | I/O boundary | Common, I/O manager, file managers; existing 68k interface first |
| P0 | Protection services without MMU | per service: limited success, defined error or no service |
| P1 | Scheduler and real-time contract | priorities, slices, preemption, inheritance; hard bounds only after measurement |
| P1 | Resource limits | fixed, growable or configurable tables; fixed limits on small targets |
| P1 | Module selection and trust | edition selection, access, CRC/parity, relocation bounds, broken modules |
| P1 | Errors, panic, diagnostics | which faults end a process or stop the kernel; small fatal path in Atomic |
| P1 | Portability | C subset, compiler needs, endianness, alignment, where assembly is allowed |
| P1 | SMP | not in version 1; contracts written so that a later SMP port stays possible |
| P1 | 6809 | level, service set, superset check |

The P0 items are settled before larger parts move into `kernel_common/`. P1 items may be refined
while parts move, but no single CPU implementation decides them on its own.

## 22. Candidates for kernel_common

Parts that exist in both kernels. Which version is the base is decided per part, together;
until then nothing is copied twice.

| 68k part | Task | x86 counterpart |
|---|---|---|
| `arena` | system memory, free list | `q9x86_arena` |
| `sysmem`, `mem` | `Q$SRqMem`/`Q$SRtMem`, process memory | `q9x86_arena`, `q9x86_svc` |
| `alarm` | alarms | `q9x86_alarm` |
| `event` | events | `q9x86_event` |
| `sema` | semaphores | `q9x86_sema` |
| `sched`, `procsleep` | queues, sleep, wake-up | `q9x86_sched` |
| `moddir`, `modsearch` | module directory, search | `q9x86_moddir`, `q9x86_mdnode` |
| `modcheck` | module header and checksum | `q9x86_modcheck` |
| `initext` | init module, extension modules | `q9x86_initmod` |
| `procapi`, `procend`, `nproc`, `chain` | fork, exit, wait, chain | `q9x86_proc`, `q9x86_task`, `q9x86_load` |
| `debug`, `trace`, `ringbuf` | diagnostic output | `q9x86_debug`, `q9x86_fmt` |
