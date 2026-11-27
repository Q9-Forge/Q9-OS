# Status of the I/O manager

German version: [status_de.md](status_de.md)

As of 2026-11-27. "Emulator" means checked by `tests/q9ioman_68k_emutest.a` on the 68k kernel
(both kernel variants, 91 checks, run by `kernel/kernel_68k/tools/ioman_emu_test.sh`); "host" means checked by the host tests.

## Services received from the kernel

| Service | Status | Notes |
|---|---|---|
| `Q$Open` | done | backends and file managers; process path = first free word; host, emulator |
| `Q$Create` | done | same path as open (create entry of the file manager); host, emulator (RBF) |
| `Q$Read`, `Q$Write` | done | host; emulator for read (backend, RBF) |
| `Q$ReadLn`, `Q$WritLn` | done | host; emulator for write line (SCF) |
| `Q$Seek`, `Q$GetStt`, `Q$SetStt` | passed on | the manager forwards them; status formats belong to the file manager; host, emulator (RBF: `SS_Pos`, `SS_Size` get and set) |
| `Q$Close` | done | frees the process path; host, emulator; process exit closes open paths (emulator) |
| `Q$Attach`, `Q$Detach` | done | device table, driver init/term, full undo on failure; host, emulator (test services) |
| `Q$Dup` | done | user count in the path descriptor; close by the last user only; image test |
| `Q$ChgDir` | done | file manager checks the directory; the manager keeps the device at `$148`/`$158` of the process; image test, emulator (relative create afterwards) |
| `Q$MakDir`, `Q$Delete` | done | name entry of the file manager; emulator (RBF) |
| `Q$SGetSt` | done | `Q$GetStt` on a system path number, as in the reference manager: only `SS_Opt` (owner or super user, else `E$Permit`) and `SS_DevNm`, answered by the manager; the file manager is not called, any other code is `E$UnkSvc`; host, emulator |

`Q$Load` is done: it always searches the execution directory (the shell passes `$80` without
the execution bit); every module of the file is entered with `Q$VModul`, the first is linked
(image test: programs are loaded from `/dd/CMDS`). `Q$GetStt` `SS_OPT` is answered by the
manager before the file manager is called; `SS_DEVNM` is answered by the manager only and not
passed on (the file managers do not know it). Every file manager call carries its service number
in the high word of `R$a7` (`$3C`) of the frame, where the file managers read it; the manager sets
it for the call and restores the caller's value afterwards (its own frames for directories and
`Q$Load` had no or another number there). An absolute name is first offered to the backends;
when none knows it, the manager restores `D1` and the status register of the frame before the
file manager runs (the failed attempt had left its error there, and RBF takes the attributes of
`Q$Create` from `D1`; found by the emulator test section `file`).

I/O calls from system state work on system path numbers, as in the reference manager: besides
the plain entries (process path numbers, user state) the manager installs second entries
`$8082`..`$808F` (dup, create, open, seek, read, write, read line, write line, get and set
status, close). They pass the number in `D0.w` on unchanged and never touch the process path
table; open and create return the system path number, dup adds a user to the same path and
returns its number, close ends one user. The kernel takes them for a TRAP from system state
(contract item 10 in `kernel/kernel_68k/docs/KERNEL_IOMAN_CONTRACT.md`): file managers and
drivers calling the manager, and the kernel closing the paths of an ending process. Checked by
the emulator test section `sys` (test service `$78`), and with the reference manager's own
second entries by the login tests.

System start: after `Q$SSvc` the entry opens the console of the init module as paths 0/1/2 and
changes to the system device (data and execution directory) through real service calls, so the
file managers get a frame built by the kernel. Errors there are not fatal; the start program
reports them. The test build skips the system start (the emulator test counts the users of `term`
and `dd` from zero). Checked by the login test with the reference boot file
(`kernel/kernel_68k/tools/ioman_login_test.sh`, both kernel variants): `/dd` stays attached, the
CF driver banner appears once instead of after every command.

`Q$PErr` prints "ERROR #ggg:nnn" on the error path and, with a message file, the matching line
and its continuation lines. `Q$IODel` refuses a module the device table uses. `Q$IOQu` keeps its
own queue table (waiter, owner); the owner wakes its waiters when it leaves a service of the
manager, and a waiter whose owner no longer exists returns. SCF, RBF and the pipe manager call
`Q$IOQu` in system state directly through the dispatch table, without a frame of this call (A5
is still the frame of the user call they serve): the entry takes the process from the register
`D0.w`, keeps all registers and touches no frame. All three are checked by
`tests/q9ioman_68k_svctest.c` in the emulator.

Waiting: a busy device is the file manager's business (RBF and SCF wait on `V_BUSY` of the
static storage with `Q$IOQu`). A busy path is the manager's, as in the reference manager: before
every file manager call it waits while another process is inside a call on the same path
(`PD_CPR`, a path shared through `Q$Fork`/`Q$Dup`), then marks the path with the caller
(`PD_CPR`, `PD_LProc`) and frees `PD_CPR` after the call; RBF relies on `PD_CPR` being set only
during a call (record locks of other paths on the same file). The emulator test section `par`
lets two processes open, read and close a file on `/dd` in turns while the other one holds its
path.

## Kept as in the original

- **No locks; system state is not preempted.** The manager's tables have no locks of their
  own, like the reference manager's. The 68k kernel does not switch away from a process inside
  a service (contract item 8 in `kernel/kernel_68k/docs/KERNEL_IOMAN_CONTRACT.md`); another
  process can only enter the manager while the first one sleeps (`Q$Sleep`, `Q$IOQu`), and those
  points are handled (path busy marks, I/O queue, re-entrance from a backend).
- **Directory devices stay attached.** `Q$ChgDir` gives the new directory device one user and
  keeps the user of the old one; `Q$Fork` copies the directory fields (`$148..$167`) without a
  user of its own, and process end does not touch them. A device that once served as a directory
  is therefore never ended. This is how the reference system works: the reference kernel copies
  the 32 bytes at fork and has no other access to them, and the reference I/O manager's
  `I$ChgDir` raises `V$USRS` of the new device (saturating at `$FFFF`) and never lowers the old
  one (checked against the 68k reference boot file). Counting directory users exactly would need a
  new fork and exit hook between kernel and manager; not planned.

## Open items

- x86 binding of the manager.
- **Access mode on read and write.** The reference manager refuses `Q$Read`/`Q$ReadLn` on a
  path opened without read or execute permission, and `Q$Write`/`Q$WritLn` without write
  permission, with `E$BMode`, before the file manager runs. This manager does not check the mode
  for file manager paths yet.

## Design decisions for the first release

The first release does what OS-9 does; extensions and improvements come after it.

- **Control commands:** through `Q$SetStt` with status codes, as in OS-9; `Q$Read`/`Q$Write`
  only for data. No separate command channel.
- **Asynchronous I/O:** none, as in OS-9. All calls are synchronous; a waiting driver lets its
  process sleep until the interrupt wakes it. Buffers and frames belong to the caller and must
  stay valid until the call returns; the manager keeps no copies.
- **Address checks:** none, as in OS-9 without memory protection. Buffers are used as passed.
  A range and rights check belongs to a kernel with memory protection.
