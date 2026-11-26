# kernel_68k

Q9 kernel for the 68k (module name `q9kernel`, system module). C sources `q9m68k_*.c/.h` and the
assembler part `q9m68k_entry.a` (module header, trap dispatcher, service entries, exception and
interrupt handlers, scheduler switch).

German version: [README_de.md](README_de.md)

| Folder / file | Contents |
|---|---|
| `q9m68k_*.c/.h`, `q9m68k_entry.a` | kernel sources |
| `build.sh` | build with the xcc/r68/l68 tool chain (Wine for r68/l68) |
| `install.sh` | installs the built modules (see below) |
| `tests/` | host tests `test_q9m68k_*.c` (30 suites) and `run_hosttests.sh` |
| `tests/modules/` | test programs and modules for the emulator (28, assembler) |
| `tools/` | build checks, boot file, emulator regression, trace and debug tools |
| `docs/` | [memory map](docs/KERNEL_MEMORY_MAP.md), [process descriptor](docs/KERNEL_PROCESS_DESCRIPTOR.md), [Q$SetSys variables](docs/KERNEL_SETSYS_VARIABLES.md), [I/O manager contract](docs/KERNEL_IOMAN_CONTRACT.md), [debug concept](docs/DEBUG_CONCEPT.md) |

## Build

```sh
./build.sh [output directory]          # default: ./build
Q9M_KERNEL_VARIANT=atomic ./build.sh   # kernel without debug code and test processes
```

| Variable | Meaning |
|---|---|
| `Q9M_KERNEL_VARIANT` | `development` (default) or `atomic` |
| `Q9M_CPU_TYPE` | `68000` (default), `68010`, `68020`, `68030`, `68040`, `68060`, `CPU32` |
| `Q9M_ENABLE_MMU`, `Q9M_ENABLE_FPU` | `auto` (default), `0`, `1` |
| `Q9M_MMU_MODE` | `flat` (default) or `hardware` |
| `Q9M_BOOT` | `test` (test process A) or `sysgo` (real start process) |
| `Q9M_TRACEBOOT` | `1` = service call trace on from the start (development kernel) |
| `Q9M_SRCDEBUG` | `"file.c ..."`: compile these files with `-g` and write line maps |
| `MWOS` | installation of the tool chain |

Before compiling, the build checks the sources: no `bsr` from `q9m68k_entry.a` to a C function
(`Q9M_FARCALL`), no overlapping kernel cells or descriptor fields, every `Q$SetSys` variable
classified, and the generated tables in `docs/` up to date. The build starts from a clean output
directory and scans every tool output for errors.

## Install

`./install.sh [build directory]` copies system modules (`q9kernel`) to `<root>/CMDS/BOOTOBJS` and
programs (`trace`) to `<root>/CMDS`; the test modules always go to `<repo>/build/68k/TESTS`.
`<root>` is `Q9_INSTALL_ROOT`, else `$Q9SDK/Q9/68k`, else `<repo>/build/68k` (with a warning).

## Tests

```sh
CC=gcc tests/run_hosttests.sh          # host tests (30 suites)
tools/kernel_regress.sh --quick        # host tests only
tools/kernel_regress.sh                # full regression with the emulator (both variants)
```

The full regression builds the kernel, assembles throw-away images from a reference boot file and
runs them in the emulator: login test with all test programs (`tools/login_shell_test.sh`), long
and parallel runs with memory and resource balance (`tools/leak_test.sh`), interrupt injection with a
1 ms tick, the own I/O manager of this repository (`tools/ioman_emu_test.sh`) and the probe tests
(startup chain, manager path, trace, broken boot modules). It needs the emulator (`FLUX`), a reference
boot file (`REFBOOT`), the os9 image tool and expect. Master images are never touched.

Compatibility with the previous kernel was checked module by module: both variants build modules
that are byte identical, apart from equal-length text changes (English messages, `Q$` names).

## Open points

- **Not taken over on purpose:** the never merged trace helpers of the previous repository
  (`q9trace_desc.c/.h`, a C trace command, `q9kernel_offsets.h`); they are superseded by
  `tests/modules/trace.a`, `tools/q9trace_decode.py` and the layout checks of the build.
- **Rare hang with a 1 ms tick:** the login test under interrupt injection hangs in about one of six
  runs in an intercept test program (`icptrte`, `icptsleep`: a signal arrives while the intercept
  routine still runs). Seen with the previous kernel as well; not found yet.
- **Not taken over:** `mbr.c`, `q9ident.c`, `q9moduleheader.c/.h/.a` with its test, `q9sysglob.a`
  (not part of the build).
- **Names kept for compatibility:** module name `q9kernel`; the system global names `Q9_D_*`; the
  extension module `tests/modules/os9p2.a` keeps its module name because it must match the extension
  list of existing init modules.
- **Text changes:** some outputs of the kernel and the test programs are English now (e.g.
  "Hello from Q9-OS", the `trace` messages and names `Q$...`); scripts outside this folder that look
  for the old texts must be adapted.
- **Candidates for `kernel_common/`** (parts with an x86 counterpart; decided together, until then
  they stay here):

| 68k part | Task | x86 counterpart |
|---|---|---|
| `arena` | system memory, free list | `q9x86_arena` |
| `sysmem`, `mem` | `Q$SRqMem`/`Q$SRtMem`, process memory | `q9x86_arena`, `q9x86_svc` |
| `alarm` | alarms | `q9x86_alarm` |
| `event` | events | `q9x86_event` |
| `sema` | semaphores | `q9x86_sema` |
| `sched`, `procsleep` | queues, sleep, wake | `q9x86_sched` |
| `moddir`, `modsearch` | module directory, search | `q9x86_moddir`, `q9x86_mdnode` |
| `modcheck` | module header and CRC | `q9x86_modcheck` |
| `initext` | init module, extension modules | `q9x86_initmod` |
| `procapi`, `procend`, `nproc`, `chain` | fork, exit, wait, chain | `q9x86_proc`, `q9x86_task`, `q9x86_load` |
| `debug`, `trace`, `ringbuf` | diagnostic output | `q9x86_debug`, `q9x86_fmt` |
