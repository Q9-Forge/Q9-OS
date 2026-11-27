# Call and return contract kernel ↔ I/O manager

German version: [KERNEL_IOMAN_CONTRACT_de.md](KERNEL_IOMAN_CONTRACT_de.md)

This document describes the contract as `q9m68k_entry.a` implements it (`Q9M_TrapCallExternal`,
`Q9M_TrapExtInvoke`, `Q9M_TrapTryManagerPathIO`, `Q9M_TrapManagerPathBookkeeping`). An I/O manager
(and every external service installed with `Q$SSvc`) must fulfil exactly this contract.
`tools/ioman_contract_check.sh` checks that the key instructions are still in the source.

## 1. Which calls go to the I/O manager

| Trigger | Target |
|---|---|
| callcode registered externally with `Q$SSvc` (`Q9M_SSvcExternalBase[callcode] != 0`) | the registered handler |
| `Q$Dup` (`$82`) and `$88..$8F` (seek, read, write, read line, write line, get status, set status, close) | the routine from `Q9M_MgrRoutineTable`, **only** if the path belongs to the manager (bit 15 in the path table word) and the path index is < 32; else the native handler |
| `Q$Open` (`$84`) | `Q9M_IOpenManagerRoutine`, except the name is exactly `/term` and the console does not run through the manager (`Q9M_ConsoleViaIOMan = 0`); then the native handler |
| `Q$Create` (`$83`) | like `Q$Open`, if registered externally |

A path of the manager carries bit 15 in its path table word. The kernel clears the bit for the time of
the call (the manager expects the raw path descriptor number) and sets it again afterwards
(`Q9M_TrapManagerPathBookkeeping`).

## 2. Input to the handler

| Register | Content |
|---|---|
| `A5` | base of the 72-byte register frame `R$` (`D0-D7/A0-A6` ascending, then `R$a7`, `R$sr`, `R$pc`, `R$fmt`) |
| `R$a7` high word (`$3C(A5)`) | callcode (not the stack pointer) |
| `R$a7` low word (`$3E(A5)`) | `D0.w` of the caller (path index), for the bookkeeping afterwards |
| `A0` | original `A0` of the caller (e.g. the path name), from `$20(A5)` |
| `A3` | static pointer of the service from the second half of the dispatch table (`USRDIS + $400 + 4*callcode`), as stored by `Q$SSvc` |
| `A4` | process descriptor of the calling process |
| `A6` | **0** (= base of the system globals, the manager addresses them relative to A6); the real `A6` of the caller is in the frame |
| others | as at the caller (`D0`, `D1`, `A1`, `A2`, …) |

State: the handler may enable interrupts again (drivers must do so). `Q9M_InTrapPath` is cleared for
the time of the call (a service call of the foreign code runs through the PEA+RTS trampoline without
an exception frame). The nesting depth `$3AC(A4)` is raised by 1 at entry and lowered by 1 afterwards
(the file managers rely on depth ≥ 1).

## 3. Return

- **Carry set = error**, error code in the register `D1.w` (not in the frame). Carry clear = success.
  The kernel keeps the CCR of the handler on its own stack at once; nothing between the return and the
  `RTE` may destroy the carry.
- `D1` stays the register value of the handler and is **not** taken from the frame.
- All other registers are written back from the frame: **the handler leaves its results in the frame**
  (`D0-D7`, `A0-A6` from `A5`).
- The way back runs with interrupts masked (`ori #$0700,sr`); afterwards the SR of the exception
  frame counts.
- Bookkeeping after the return: successful `Q$Open`/`Q$Create` → the new path (low word of `R$d0`)
  is marked as manager path; `Q$Dup` → the original is marked again, on success also the new path;
  `$88..$8F` → the original is marked again (after a close the entry is 0).

## 4. Co-users

`Q$Fork` copies manager paths without raising the count of the manager. The kernel therefore keeps a
surplus count per path descriptor, `Q9M_MgrRefs` (`refs = path table entries − count of the manager`).
`Q$Close` with `refs > 0` only counts down and succeeds without calling the manager; only the last
co-user really closes. At process end (`Q$Exit`) an ordinary `Q$Close` is issued for every manager
path.

## 5. Consequences for an I/O manager

1. Success/error only through carry + `D1.w`; results in the `R$` frame.
2. Read the callcode from the high word of `R$a7`, not from a register.
3. Expect `A6 = 0`; reach the own static memory through `A3` (service static).
4. Do not expect `A4` to be kept: the kernel sets it again after the call.
5. C functions are called from the kernel with `Q9M_FARCALL` (register neutral; `build.sh` refuses a
   `bsr` to a C function). A manager written in C is bound through an entry table with a register
   interface like a driver (A1, A2, D0, D2 → carry/D1.w).
6. Services that system code calls directly through the system dispatch table (`pea`, `move.l
   code*4(a3),-(sp)`, `rts`) get no frame of their own: A5 is whatever the caller had, usually
   the frame of the user call it serves. The reference file managers SCF, RBF and the pipe
   manager do this with `Q$IOQu` ($2B); such a service takes its input from the registers, must
   not write a frame and keeps all registers. (Their other calls of the manager, `Q$Attach`,
   `Q$Detach`, `Q$Write`, `Q$WritLn`, go through the TRAP.)
7. Memory from `Q$SRqMem`/`Q$SRqCMem` that the manager, a file manager or a driver requests
   belongs to the system, not to the process that is current: only a TRAP from user state makes
   the current process the owner (returned at its `Q$Exit`). Device static storage, path
   descriptors and buffers therefore survive the process during whose call they were requested.
8. System state is not preempted, as in OS-9: while a process is inside an external service
   (pre-emption counter `$3AC` of the process descriptor > 0; the trap path raises it around
   the handler, the file managers around driver calls), the timer does not switch away from it
   and `Q$AProc` does not switch at once; the switch follows at the first tick after the
   service. The manager, the file managers and the drivers therefore need no locks of their
   own; they give up the CPU only by sleeping (`Q$Sleep`, `Q$IOQu`) or by ending the service.
9. `Q$SGetSt` ($92) takes a system path number in `D0.w`, not a process path. When the manager
   installs it, the trap path passes every call to the manager without looking at the process
   path table; the kernel's own handler is used only while no manager has installed it.
10. System state. As in OS-9 a TRAP from user mode (supervisor bit clear; every program runs in
    user mode, docs/USER_STATE_PLAN.md) is user state. A TRAP from supervisor mode counts as
    system state when the caller is a service itself: an own kernel handler (nested TRAP) or an
    external one (pre-emption counter `$3AC` > 0); kernel processes at their top level (idle,
    built-in test processes, the start of the I/O manager) count as user state. Such a TRAP goes through the system dispatch table (data pointer from its second
    half). Its I/O services carry system path numbers: the kernel calls the manager's
    system-state routine (the `$80xx` entry of the `Q$SSvc` table, else the plain one), does not
    look at the process path table and tags nothing. A `Q$Close` of a descriptor with extra users
    from `Q$Fork` only counts down, as on the process path. At process end the kernel closes each
    manager path this way with its system path number and clears the process path word itself.

## 6. Check against the generated 68k code

The contract is checked in the emulator against the real kernel code, not only in the source: the
extension module `tests/modules/os9p2.a` installs the test handler `$73` with `Q$SSvc` at cold start,
and `tests/modules/iomvtest.a` (login test, block 20, both kernel variants) calls it through the
ordinary `trap #0` path, i.e. through `Q9M_TrapCallExternal`/`Q9M_TrapExtInvoke`.

| Contract item | checked by |
|---|---|
| `A6 = 0`, `A4` = current process, `A3` = service static, `A0` from `R$a0`, depth `$3AC(A4) ≥ 1`, `D1` = caller `D1` | handler bit mask, output `vt in=FF` |
| `R$a7` high word = callcode, low word = caller `D0.w` | bits 2 and 3 of the same mask |
| success = carry clear; `D1` is the **register value** of the handler, not `R$d1` | `vt ok cc=00`, `vt d1=11` (handler: register `$1111`, frame `$2222`) |
| results in the frame are written back | `vt a1=01` (`R$a1 = $A1A1A1A1`) |
| other registers are kept | `vt keep=01` (`D3`, `D7`, `A2`) |
| error = carry set, code in `D1.w` | `vt err cc=01`, `vt err d1=E7` |

`tests/modules/uaccttest.a` (block 19) and `tests/modules/p2test.a` (block 13) check the same path for
a service the kernel itself calls nested (`Q$UAcct`) and for the static memory through `A3`. The own
I/O manager of this repository is checked by `tools/ioman_emu_test.sh`.

## 7. Open

- The C compiler has no register interface for a manager module yet; this only matters for an I/O
  manager whose entries are written in C.
