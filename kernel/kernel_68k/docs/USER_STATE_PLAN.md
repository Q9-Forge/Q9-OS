# User state for programs (plan)

German version: [USER_STATE_PLAN_de.md](USER_STATE_PLAN_de.md)

As of 2026-11-28.

## Why

OS-9/68k runs programs in user mode (supervisor bit clear) and services in system state (supervisor
mode, on a system stack of the process). The 68k kernel here starts every process with
SR = `$2000` (supervisor). This dates from the first scheduler (August 2026): the two test
processes were kernel routines, and every later process kept the same start frame. Services run
on the stack of the calling program (the kernel adds 4 KB to every program block for that).

Consequences:

- Programs may execute privileged instructions (change SR, mask interrupts); under OS-9 they raise
  a privilege violation.
- System state cannot be read from the CPU. The trap path uses a substitute (the caller is a
  service itself: nested kernel handler or pre-emption counter `$3AC` > 0), see contract item 10
  in [KERNEL_IOMAN_CONTRACT.md](KERNEL_IOMAN_CONTRACT.md).
- A program sees S = 1 in its status register.

## How the reference kernel does it

Checked against the disassembly of the reference kernel (`Q9-OS-ghidra/full_dump.tsv`):

- The system stack of a process lies at the end of its process descriptor. `D_ProcSz` (`$3E2`)
  = fixed part + system stack size, rounded up to the memory block size; the stack size comes
  from the init module (word `$7E`, `$5DC` = 1500 bytes in the reference init), with a minimum.
- `P$sp` (`$08`) is the saved system stack pointer, `P$usp` (`$0C`) the saved user stack pointer.
  The trap exit stores both (`move.l SP,8(A4)`, `move USP,A0`, `move.l A0,$C(A4)`).
- Word `$3B0` of the descriptor = offset of the stack top, `$3B2` = stack size; a guard long
  `"Jimi"` (`$4A696D69`) at the lowest stack address is checked on the way back to user state.
- The register image of a process is 72 bytes at the top of its system stack.

## Steps

Each step ends with the full kernel regression (21 stages), the host tests and the I/O manager
emulator test, and is merged on its own.

1. **System stack in the descriptor.** Process descriptor size grows from `$400` to `$2000`
   (fields stay in `$000`..`$3FF`, system stack `$400`..`$1FFF`); one definition in
   `q9m68k_config.h` instead of four. Guard long `"Jimi"` at `$400`. `D_ProcSz` reports the new
   size. `P$usp` (`$0C`) is reserved. No change of behaviour.
2. **Programs in user mode.** Start frames (fork, chain, intercept) go onto the system stack with
   SR = `$0000`; `P$usp` = program stack. Every switch path (timer, sleep, wait, exit, signal
   delivery, debugger) saves and restores USP. Services that read the caller's stack take USP
   instead of A7 (`R$a7`). The frame check accepts user-mode frames. Kernel-internal processes
   (idle) stay in supervisor mode.
3. **Cleanup.** System state = supervisor bit of the caller (as OS-9); the substitute of contract
   item 10 goes. The 4 KB service reserve in program blocks goes. A privilege violation in a
   program is handled like any other program exception (`Q$STrap` handler or process end with the
   error). Measure the real system stack use (high-water mark in the development kernel) and set
   the stack size from the init module as the reference kernel does, with a minimum the C kernel
   needs.

## Status

| Step | State |
|---|---|
| 1 | done (PR #55) |
| 2 | done: programs run in user mode (emulator test section `user`, PR #56) |
| 3 | done (stack size from the init module: see below) |

Step 2 in detail: `Q9M_ProcFork` builds the start frame at the top of the system stack with
SR = `$0000` and sets `P$usp`; `Q$Chain` builds it in the new block and `Q9M_SysFChain` copies it
to the top of the system stack at the end. Every place that leaves a process saves USP
(`Q9M_UspSave`), every place that enters one loads it (`Q9M_ResumeTrapFlag`). The intercept link
grows by the user stack pointer of the main program (gap 76 bytes), which `Q$RTE` restores. The
debugger reports A7 from `P$usp` for a program in user mode. The timer frame check accepts a
user-mode frame inside the system stack.

Step 3 in detail: an exception in a program without its own handler ends the process with exit
status 100 + vector number through the exit stub (`Q9M_ExcTrap`; the reference kernel does the
same with `addi.w #$64`); a fault in supervisor mode still halts with the diagnosis. A TRAP from
user mode is user state by the supervisor bit; the substitute of contract item 10 is left only
for callers in supervisor mode (services, and kernel processes at their top level, which count
as user state like programs). Fork and chain no longer add the 4 KB service reserve to the
program block. The development kernel checks the guard long when a descriptor is freed and
stops with trace operation `$30` if it is broken.

Stack size from the init module, as the reference kernel: `D_ProcSz` = `$400` + system stack
size (init word `$7E`), rounded up to 16 bytes, kept at `$3E2`; every user (process pool, start
frames, the timer frame check, `Q$Chain`) reads it from there. A stack size below 1500 bytes
(`$5DC`, the minimum of the reference kernel) is replaced by the minimum with the warning of the
reference kernel ("kernel: Warning - proc desc stack size [Init] too small, ignored"); an init
module too short for `$7E` takes the minimum silently. The C kernel adds a fixed reserve of
`$600` bytes, so with the reference init the descriptor is `$FE0` bytes (stack 3036 bytes; it was
`$2000` before).

Measurement (2026-11-28, development kernel, whole regression): the system stack was filled with
a pattern when the descriptor was taken and searched when it was freed (2056 process ends). Most
processes used 500 to 770 bytes; the most was `$578` = 1400 bytes, in the emulator test of the
own I/O manager (its services are compiled C). That is close to the 1500 bytes of the reference
init and does not cover paths the regression does not reach (nested interrupts, deep file manager
calls), hence the reserve. The measuring code was temporary and is not part of the kernel.
