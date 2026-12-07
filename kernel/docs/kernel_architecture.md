# Q9 kernel architecture and internal ABI

German version: [kernel_architecture_de.md](kernel_architecture_de.md)

Status: version 0.2 (2026-12-06). **MUST**, **MUST NOT**, **SHOULD** and **MAY** are normative;
**open** marks matters still to be decided. The stateless foundation and kernel-policy layer in
`kernel/kernel_common/` (23 components, 20 host test suites / 120 C89/C11 configurations) is
implemented and wired across `kernel_68k`, `kernel_x86` and `kernel_arm64`.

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
| ARM64 | `kernel_arm64/` (64-bit LP64, `virt` and Pi 400 with byte-identical relocatable `kernel.mod` and `boot_environment.h` contract) | third reference |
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
- **Platform port**: RAM map, timers, interrupt controllers, early console, boot parameters,
  DMA limits, device acknowledgement.

## 5. Types, errors and build model

`kernel/kernel_common/q9k_base.h` supports both 32-bit (`68k`, `x86`) and 64-bit LP64 (`ARM64`)
targets without depending on the width of `long` or host pointers. Fixed-width types (`uint8_t`,
`int16_t`, `uint16_t`, `int32_t`, `uint32_t`, `size_t`, `uintptr_t`) come from `<stdint.h>` or
the `Q9K_NO_STDINT` fallback (for toolchains without `<stdint.h>` such as the 68k cross compiler),
with compile-time checks including `sizeof(uintptr_t) == sizeof(void *)`. `long`, `unsigned long`
and `UL` integer suffixes MUST NOT be used in `kernel_common/`. Stored formats use explicit
endian-safe readers and writers (`q9k_endian`); Common pointers are never stored as physical,
module or user addresses.

`kernel_common/` uses a **dual-linkage model** from a single C89/C11 source base:

- **External linkage (default):** each `q9k_*.c` file is compiled once and linked as an object
  file (used by `kernel_68k/build.sh` with `-dQ9K_NO_STDINT`, `kernel_x86/build.sh` and
  `kernel_arm64/build.sh` with `-DQ9K_EXTERNAL_LINKAGE`).
- **Header-only (`Q9K_HEADER_ONLY`):** defining `Q9K_HEADER_ONLY` before the first `q9k_*.h`
  include turns `Q9K_API`/`Q9K_PRIVATE` into `static inline` and pulls in the matching `.c`
  implementation (used by single-file host tests and standalone test builds). `q9k_base.h`
  enforces a mode-mix guard so both modes cannot be mixed accidentally inside one translation unit.

Common returns `Q9K_ERR_OK` (`0`) or shared `Q9K_ERR_*` values (`q9k_errno.h`). Each ABI adapter
maps them explicitly where its external error space differs (see Section 22). The shared error set
covers invalid argument or address, memory or resource shortage, not found, exists, busy,
permission, unsupported, timeout, interrupted, corrupt, would block and unknown service.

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

6809, 68k, x86 and ARM64 keep target-appropriate loaders and ABI adapters while sharing neutral
validation and directory logic where formats align (`q9k_modcheck` across 68k/x86/ARM64;
`q9k_module`, `q9k_initmod` and `q9k_moddir` across little-endian x86 and ARM64). Every parser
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

## 19. Resource limits

Limits for processes, threads, paths, modules, events, alarms and IRQs are explicit. Small
targets may use fixed tables; growable configurations still have maxima and a defined failure.
No growth in IRQ context; init values are checked for range and overflow.

## 20. Conformance and order of work

A conforming port keeps target registers and service numbers out of Common, reads formats
endian- and bounds-safe, maps every external call to adapter, service and error, keeps the
required contexts, changes wait states atomically, honours MMU policies, has Development
diagnostics and none in Atomic, leaves no half-built objects on corruption or shortage, and keeps
the 68k, x86 and ARM64 kernels buildable and bootable.

Order and progress:

1. Common types, status values, dual-linkage base (`q9k_base`, `q9k_errno`) — **done**.
2. Endian, module integrity, string, arena and formatter primitives (`q9k_endian`, `q9k_modcheck`,
   `q9k_string`, `q9k_arena`, `q9k_ringbuf`, `q9k_date`, `q9k_bitmap`, `q9k_fmt`) — **done**.
3. Shared little-endian module validation, init parser and module directory (`q9k_module`,
   `q9k_initmod`, `q9k_moddir`) — **done** (`kernel_arm64/build.sh` compiles zero `kernel_x86/*.c`).
4. Kernel policy & diagnostics building blocks (`q9k_time`, `q9k_sched`, `q9k_event`, `q9k_sig`,
   `q9k_sema`, `q9k_alarm`, `q9k_trace`, `q9k_irqtab`, `q9k_lock`, `q9k_proc`) — **done**.
5. Final P0 process/thread, lock order and I/O boundary decisions — **open**.
6. Shared process/thread lifecycle, waits and `ioman_common` — **open**.
7. MMU policy of the init module — **open**.
8. Further CPUs (6809), buddy allocator, perhaps SMP — **open**.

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

## 22. Implemented `kernel_common/` modules and verified ABI boundaries

The stateless foundation and kernel-policy layer in `kernel/kernel_common/` (23 components) is
implemented and verified across 20 host test suites in 6 C89/C11 configurations each (120 test
runs, `-Wall -Wextra -Werror -pedantic`, external, `Q9K_HEADER_ONLY` and `Q9K_NO_STDINT`). As a
key decoupling milestone, `kernel/kernel_arm64/build.sh` now compiles **zero** `.c` files from
`kernel/kernel_x86/`.

| Module | Scope | Consumers |
|---|---|---|
| `q9k_base` | Fixed-width types (`Q9K_NO_STDINT`), dual-linkage & mode-mix guard | 68k, x86, ARM64 |
| `q9k_errno` | Shared Q9-System kernel error codes (`Q9K_ERR_*`) | 68k, x86, ARM64 |
| `q9k_endian` | Endian- and alignment-safe 16/32-bit readers & writers | 68k, x86, ARM64 |
| `q9k_modcheck` | 24-bit module CRC (`0x800063`) and 16-bit header parity | 68k, x86, ARM64 |
| `q9k_string` | Byte-wise memory/string primitives, module name match, optional libc wrappers | 68k, x86, ARM64 |
| `q9k_arena` | 16-byte-granularity system memory arena (free list, coalescing) | 68k (`round_up`), x86, ARM64 |
| `q9k_module` | Little-endian module validation and initialised-data relocation | x86, ARM64 |
| `q9k_initmod` | Little-endian `"init"` configuration module parser | x86, ARM64 |
| `q9k_moddir` | Hierarchical module directory, lookup, revision replacement, link counts | x86, ARM64 |
| `q9k_ringbuf` | Record-oriented ring buffer (overwrite/halt, lost-record marker) | 68k (ready for x86/ARM64) |
| `q9k_date` | Calendar & Julian day arithmetic (`Q$Julian`/`Q$Gregor`, bounded 32-bit) | 68k (ready for x86/ARM64) |
| `q9k_bitmap` | MSB-first bitmap allocator (`Q$SchBit`/`Q$AllBit`/`Q$DelBit`) | 68k (ready for x86/ARM64) |
| `q9k_fmt` | Freestanding `printf`/`snprintf` formatter (native-width arithmetic) | x86 (ready for 68k/ARM64) |
| `q9k_time` | Overflow-free 32-bit `1/256` s interval (`floor`/`ceil`) & `Q$Sleep` decoding | 68k, x86, ARM64 |
| `q9k_sched` | Priority/aging policy (`age_step`/`age_capped`) & intrusive `Q9K_QLink` queue | 68k, x86, ARM64 |
| `q9k_event` | Signed 32-bit saturating add, range checks & event name helpers (`Q$Event`) | 68k, x86 (ready for ARM64) |
| `q9k_sig` | Signal classification, `Q$SigMask` step, reserved-slot rule & `Q9K_SigQueue` | 68k, x86, ARM64 |
| `q9k_sema` | Semaphore count/state transitions & `Q9K_QLink`-backed `Q9K_Sema` (`Q$Sema`) | 68k, x86 (ready for ARM64) |
| `q9k_alarm` | Countdown/cyclic step, unsigned wrap-safe deadline & abs-to-ticks (`Q$Alarm`) | 68k, x86 (ready for ARM64) |
| `q9k_trace` | 12-byte big-endian trace wire format, event filter & `Q9K_RingBuf` lost formatter | 68k (ready for x86/ARM64) |
| `q9k_irqtab` | Priority-ordered `Q$Irq` polling table, conflict rules & vector dispatch | x86 (ready for 68k/ARM64) |
| `q9k_lock` | Kernel lock state machine (`Q$Acqlk`/`Q$Caqlk`/`Q$Rellk`/`Q$Ddlk`) & `Q9K_QLink` waiter handoff | x86 (ready for 68k/ARM64) |
| `q9k_proc` | Process states, wrap-safe 16-bit PID allocator, wait/owner checks & memory blocks | x86 (ready for 68k/ARM64) |

### Verified ABI boundaries kept in target adapters

The integration across all three kernels verified several genuine ABI differences that MUST stay
in the target adapters rather than being papered over inside `kernel_common/`:

- **Memory and module layouts:** 68k keeps fixed RAM layouts (`Q9_D_ARENA` at `$03FC`,
  `Q9_D_MODDIR` at `$03C`), big-endian `$30`-byte headers and 3-byte CRC; x86 and ARM64 use
  little-endian `$58`-byte headers with a 4-byte check sequence and architecture-specific sync
  words (`Q9K_MODULE_SYNC` `0x4AFC` on x86 vs. `0xFF79` on ARM64).
- **Error-code mappings:** 68k keeps its event error codes (`0xBD..0xBF`, `0xF8`) and
  `Q9M_E_BNAM = 0xCE` where they differ from x86/ARM64 `Q9K_ERR_EV*`.
- **Signal codes:** ARM64 defines `Q9A_S_KILL = 4` (`kernel_arm64/abi.h`), whereas 68k and x86
  use `Q9K_SIG_KILL = 0`.
- **Scheduler aging above `max_age`:** x86 uses step-by-one capped aging (`q9k_sched_age_capped`),
  ARM64 resets high-priority waiting processes above `max_age` to `priority` (`q9k_sched_age_step`),
  and 68k leaves pre-aged high-priority processes unchanged once `max_age` is raised.
- **Event name rules:** 68k matches event names case-sensitively (max. 11 printable non-space
  characters, non-NUL-terminated); x86 matches NUL-terminated names ASCII case-insensitively
  (max. 63 characters).

### Next phase

After open ARM64 pull requests are aligned and merged:

1. Remove the remaining `#include "q9x86_*.h"` facade headers in `kernel_arm64/` so ARM64 includes
   `kernel_common/q9k_*.h` directly everywhere.
2. Settle the P0 architecture decisions (Section 21) for unified process/thread lifecycles,
   locking order and `ioman_common/`.
