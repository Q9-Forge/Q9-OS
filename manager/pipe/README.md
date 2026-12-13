# pipe – pipe file manager

German version: [README_de.md](README_de.md)

`pipeman` connects processes through an in-memory FIFO of 1024 bytes:

- `/pipe` opens a new anonymous pipe; the shell uses it for `a ! b`.
- `/pipe/name` joins the named pipe, or creates it (names up to 28 characters, case is ignored).
- `Q$Read` returns as soon as some data arrived, `Q$ReadLn` at the end of a line; reading an
  empty pipe without a writer returns `QErr$EOF`.
- `Q$Write` blocks until everything is in the pipe; writing to a full pipe without a reader
  returns `QErr$Write`.
- GetStat: `SS_Ready`, `SS_Size`, `SS_EOF`; SetStat: `SS_SSig` (signal on data), `SS_Relea`.

## Files

| File | Content |
|---|---|
| `pipe_common/q9pipe.c` | shared 32-bit file manager for x86 and ESP32 |
| `tools/image/x86/build_manager.sh`, `pipe_esp32/` | port-specific module entries and kernel calls |
| `pipe_68k/q9pipe.c` | the 68k file manager in C |
| `pipe_68k/q9pipe_68k_entry.a` | module header, entry table, kernel adapters |
| `build.sh` | build with the QCC chain (module `build/pipeman`, owner 0.0) |
| `tests/run_pipe_test.sh` | emulator test: boot with this `pipeman`, login, pipelines |

## Build and test

```sh
export Q9SDK=/path/to/Q9SDK
sh build.sh
bash tests/run_pipe_test.sh            # development kernel; "atomic" as argument
```

The test builds the 68k kernel, replaces `pipeman` in the reference boot file, boots in the
emulator and checks `echo ! grep`, `dir ! grep`, a long transfer (`dump ! count -l`) and a
three-stage pipeline. `Q9_PIPE_REFERENCE=1` runs the same test with the reference module.

## Portable manager

x86, ESP32 and ARM64 use the same FIFO implementation. The service block
binding in `pipe_common/q9pipe.c` removes each temporary job from the
queue before sleeping. The native request binding can keep a job queued
until completion or cancellation.

ARM64 builds include a separate `pipeman.mod` file manager and `pipe.mod`
descriptor. `pipe_common/pipe.c` owns the FIFO, names, pending operations and
endpoint reference counts; it contains no register frames or process layouts.
The older 68k adapter retains its existing interface and shares the ring-index
helper. A future 68k adapter can use the complete portable manager as well.

The descriptor in `pipe_arm64/desc/pipe.json` selects the manager and buffer size
(default 1024 bytes, supported range 64–65536). No hardware driver is needed.
IOMan attaches it lazily through normal descriptor lookup. Private state and
FIFO storage come from the system allocator. Kernel/device module references
are retained for the attachment lifetime.

Supported ARM64 behavior:

- `/pipe` creates a fresh anonymous FIFO; `/pipe/name` opens or creates a named
  FIFO. Names are case-insensitive and limited to 28 printable characters.
- Open modes select read, write, or both. Dup and Fork retain the shared endpoint;
  Close, Chain's surplus-path cleanup, and process exit release their references.
- Reads block without data while another user can write. ReadLn waits for CR,
  the requested count, or EOF. Writes block until all requested bytes fit;
  WritLn stops after CR. Anonymous full pipes with no possible reader return
  E$Write. Named full pipes wait for a future reader.
- An unused anonymous pipe is freed immediately. A named pipe with unread data
  survives its last close; it is freed after its data is drained and its last
  path closes. `del /pipe/name` discards a closed named pipe; open pipes are busy.
- `dir /pipe` and `dir -e /pipe` read a snapshot of named pipes through native
  32-byte directory records and descriptor queries.
- GetStat supports SS_Ready, SS_Size, SS_EOF, SS_FD and SS_FDInf. SetStat supports
  SS_Size (zero flushes; nonzero leaves the size unchanged), SS_SSig and SS_Relea.
  SS_SSig is a one-shot notification delivered to the registering process.
- Seek, device-specific options, subdirectories, and forced removal of open
  pipes are unsupported. This implements the OS-9/OS-9000 file-manager model;
  it does not claim binary compatibility with Microware's private layouts.

IOMan copies pending write bytes and read destinations into owned job storage.
No user pointer survives suspension. The existing scheduler's I/O readiness
mechanism resumes blocked processes; cancellation removes the job before its
storage or a caller allocation can be reused. No new pipe-specific kernel
system call or board-dependent kernel logic is required.

The ARM64 shell supports up to eight external-command stages, with either OS-9
`!` or `|` separators, per-stage redirection, and background pipelines. It starts
all stages before waiting, inherits only paths 0–2, and closes its temporary pipe
references so EOF can propagate. Quoted separators remain ordinary text.
Malformed pipelines are rejected before creating redirected files.

```text
echo hello ! grep hello
list /dd/input ! qsort > /dd/sorted
echo hello | count -l
echo saved > /pipe/message
dir /pipe
list /pipe/message
```

Validation:

```sh
python3 manager/pipe/tests/run_common_test.py
python3 kernel/ports/arm64/tests/pipe_descriptor_test.py
python3 kernel/ports/arm64/tests/pipe_test.py
Q9A_MMU=identity Q9A_TEST_BUILD_DIR=kernel/ports/arm64/build/pipe-identity \
  python3 kernel/ports/arm64/tests/pipe_test.py
```

The host tests use ASan/UBSan. QEMU tests exercise the real manager module,
concurrent binary backpressure, partial-line reads, EOF, write errors, status and
signal notifications, intercepted-buffer cancellation, failed pipeline setup,
named-pipe listing/lifetime, background execution and repeated-use memory cleanup.
